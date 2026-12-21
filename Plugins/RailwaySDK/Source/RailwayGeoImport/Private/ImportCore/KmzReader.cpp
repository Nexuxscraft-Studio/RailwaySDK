#include "ImportCore/VectorReaders.h"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <set>
#include <string>

namespace Railway::Geo
{
namespace
{
using ESeverity = FGeoImportIssue::ESeverity;

std::uint32_t U16(std::string_view B, std::size_t P)
{
    return static_cast<std::uint32_t>(static_cast<unsigned char>(B[P])) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(B[P + 1])) << 8);
}
std::uint32_t U32(std::string_view B, std::size_t P) { return U16(B, P) | (U16(B, P + 2) << 16); }

std::uint32_t Crc32(const unsigned char* Data, std::size_t Size)
{
    static std::uint32_t Table[256];
    static const bool bInit = []
    {
        for (std::uint32_t I = 0; I < 256; ++I)
        {
            std::uint32_t C = I;
            for (int K = 0; K < 8; ++K) C = (C & 1) ? 0xEDB88320u ^ (C >> 1) : C >> 1;
            Table[I] = C;
        }
        return true;
    }();
    (void)bInit;
    std::uint32_t C = 0xFFFFFFFFu;
    for (std::size_t I = 0; I < Size; ++I) C = Table[(C ^ Data[I]) & 0xFF] ^ (C >> 8);
    return C ^ 0xFFFFFFFFu;
}

struct FEntry
{
    std::string Name;
    std::uint32_t Flags = 0, Method = 0, Crc = 0;
    std::uint64_t Compressed = 0, Uncompressed = 0, DataOffset = 0;
};

// Rejects absolute paths, drive letters, empty or dot segments and control characters.
bool SafeEntryName(const std::string& Name)
{
    if (Name.empty() || Name.size() > 1024 || Name[0] == '/' || Name[0] == '\\') return false;
    if (Name.find(':') != std::string::npos) return false;
    std::string Segment;
    for (std::size_t I = 0; I <= Name.size(); ++I)
    {
        const char C = I < Name.size() ? Name[I] : '/';
        if (static_cast<unsigned char>(C) < 0x20) return false;
        if (C == '/' || C == '\\')
        {
            if (Segment == ".." || Segment == ".") return false;
            if (Segment.empty() && I != Name.size()) return false; // "a//b"
            Segment.clear();
        }
        else Segment += C;
    }
    return true;
}

std::string Lower(std::string S)
{
    for (char& C : S) C = static_cast<char>(std::tolower(static_cast<unsigned char>(C)));
    return S;
}

bool EndsWith(const std::string& S, const char* Suffix)
{
    const std::string X(Suffix);
    return S.size() >= X.size() && S.compare(S.size() - X.size(), X.size(), X) == 0;
}
}

FGeoVectorDataset ReadKmz(std::string_view B, const FGeoVectorReadOptions& Options, const FInflateRaw& Inflate)
{
    FGeoVectorDataset Fail;
    Fail.Format = EVectorFormat::Kmz;
    Fail.Crs = {"EPSG", "4326", true, true, "KMZ container of OGC KML 2.2"};
    const auto& L = Options.Limits;
    auto Reject = [&](EGeoImportStatus Code, const char* Rule, const std::string& Message)
    {
        Fail.AddIssue(ESeverity::Error, Code, Rule, Message);
        return Fail;
    };
    if (B.size() > L.MaxKmzUncompressedBytes || B.size() > 0xFFFFFFFFull)
        return Reject(EGeoImportStatus::LimitExceeded, "KMZ-LIMIT", "KMZ file exceeds the size limit.");
    if (B.size() < 22 || U32(B, 0) != 0x04034b50)
        return Reject(EGeoImportStatus::FormatError, "KMZ-ZIP", "Not a ZIP archive.");

    std::size_t Eocd = std::string_view::npos;
    const std::size_t Lowest = B.size() > 22 + 65535 ? B.size() - 22 - 65535 : 0;
    for (std::size_t P = B.size() - 22 + 1; P-- > Lowest;)
        if (U32(B, P) == 0x06054b50 && P + 22 + U16(B, P + 20) == B.size()) { Eocd = P; break; }
    if (Eocd == std::string_view::npos) return Reject(EGeoImportStatus::FormatError, "KMZ-ZIP", "ZIP end of central directory not found.");
    const std::uint32_t Disk = U16(B, Eocd + 4), CdDisk = U16(B, Eocd + 6);
    const std::uint32_t Count = U16(B, Eocd + 10), CdSize = U32(B, Eocd + 12), CdOffset = U32(B, Eocd + 16);
    if (Count == 0xFFFF || CdSize == 0xFFFFFFFFu || CdOffset == 0xFFFFFFFFu)
        return Reject(EGeoImportStatus::Unsupported, "KMZ-ZIP64", "ZIP64 archives are not supported.");
    if (Disk != 0 || CdDisk != 0 || Count != U16(B, Eocd + 8))
        return Reject(EGeoImportStatus::Unsupported, "KMZ-ZIP", "Multi-volume ZIP archives are not supported.");
    if (Count > L.MaxKmzEntries) return Reject(EGeoImportStatus::LimitExceeded, "KMZ-LIMIT", "KMZ contains too many entries.");
    if (std::uint64_t(CdOffset) + CdSize > Eocd) return Reject(EGeoImportStatus::FormatError, "KMZ-ZIP", "Central directory outside the archive.");

    std::vector<FEntry> Entries;
    std::set<std::string> Names;
    std::uint64_t TotalUncompressed = 0, TotalCompressed = 0;
    std::size_t P = CdOffset;
    for (std::uint32_t I = 0; I < Count; ++I)
    {
        if (P + 46 > std::size_t(CdOffset) + CdSize || U32(B, P) != 0x02014b50)
            return Reject(EGeoImportStatus::FormatError, "KMZ-ZIP", "Corrupt central directory.");
        FEntry E;
        E.Flags = U16(B, P + 8);
        E.Method = U16(B, P + 10);
        E.Crc = U32(B, P + 16);
        E.Compressed = U32(B, P + 20);
        E.Uncompressed = U32(B, P + 24);
        const std::uint32_t NameLen = U16(B, P + 28), Extra = U16(B, P + 30), Comment = U16(B, P + 32);
        const std::uint32_t Local = U32(B, P + 42);
        if (P + 46 + NameLen + Extra + Comment > std::size_t(CdOffset) + CdSize)
            return Reject(EGeoImportStatus::FormatError, "KMZ-ZIP", "Corrupt central directory entry.");
        E.Name.assign(B.substr(P + 46, NameLen));
        P += 46 + NameLen + Extra + Comment;
        if (!SafeEntryName(E.Name))
            return Reject(EGeoImportStatus::SecurityRejected, "KMZ-TRAVERSAL",
                          "Unsafe entry path '" + E.Name.substr(0, 120) + "' (absolute, drive, '..' or control characters).");
        if (!Names.insert(Lower(E.Name)).second)
            return Reject(EGeoImportStatus::SecurityRejected, "KMZ-DUPLICATE-ENTRY", "Duplicate entry '" + E.Name + "'.");
        if (E.Name.back() == '/' || E.Name.back() == '\\')
        {
            if (E.Uncompressed != 0) return Reject(EGeoImportStatus::FormatError, "KMZ-ZIP", "Directory entry with data.");
            continue;
        }
        if (E.Flags & 0x41) return Reject(EGeoImportStatus::Unsupported, "KMZ-ENCRYPTED", "Encrypted ZIP entries are not supported.");
        if (E.Method != 0 && E.Method != 8)
            return Reject(EGeoImportStatus::Unsupported, "KMZ-METHOD", "Unsupported compression method in '" + E.Name + "'.");
        if (E.Method == 0 && E.Compressed != E.Uncompressed)
            return Reject(EGeoImportStatus::FormatError, "KMZ-ZIP", "Stored entry size mismatch in '" + E.Name + "'.");
        if (E.Uncompressed > 0 && (E.Compressed == 0 || double(E.Uncompressed) > L.MaxKmzRatio * double(E.Compressed)))
            return Reject(EGeoImportStatus::SecurityRejected, "KMZ-RATIO",
                          "Compression ratio of '" + E.Name + "' exceeds the limit (possible ZIP bomb).");
        TotalUncompressed += E.Uncompressed;
        TotalCompressed += E.Compressed;
        if (TotalUncompressed > L.MaxKmzUncompressedBytes)
            return Reject(EGeoImportStatus::SecurityRejected, "KMZ-RATIO", "Total uncompressed size exceeds the limit (possible ZIP bomb).");
        if (std::uint64_t(Local) + 30 > CdOffset || U32(B, Local) != 0x04034b50)
            return Reject(EGeoImportStatus::FormatError, "KMZ-ZIP", "Invalid local header for '" + E.Name + "'.");
        const std::uint32_t LocalName = U16(B, Local + 26), LocalExtra = U16(B, Local + 28);
        E.DataOffset = std::uint64_t(Local) + 30 + LocalName + LocalExtra;
        if (E.DataOffset + E.Compressed > CdOffset || B.substr(Local + 30, LocalName) != E.Name || U16(B, Local + 8) != E.Method)
            return Reject(EGeoImportStatus::FormatError, "KMZ-ZIP", "Local header of '" + E.Name + "' does not match the central directory.");
        Entries.push_back(std::move(E));
    }
    if (TotalUncompressed > 0 && double(TotalUncompressed) > L.MaxKmzRatio * double(TotalCompressed))
        return Reject(EGeoImportStatus::SecurityRejected, "KMZ-RATIO", "Total compression ratio exceeds the limit (possible ZIP bomb).");

    const FEntry* Main = nullptr;
    for (const auto& E : Entries)
        if (Lower(E.Name) == "doc.kml") { Main = &E; break; }
    for (int Pass = 0; Pass < 2 && !Main; ++Pass)
        for (const auto& E : Entries)
            if (EndsWith(Lower(E.Name), ".kml") && (Pass == 1 || E.Name.find_first_of("/\\") == std::string::npos)) { Main = &E; break; }
    if (!Main) return Reject(EGeoImportStatus::FormatError, "KMZ-NO-KML", "The KMZ contains no .kml document.");
    if (Main->Uncompressed > L.MaxFileBytes) return Reject(EGeoImportStatus::LimitExceeded, "KMZ-LIMIT", "Main KML document exceeds the size limit.");

    std::string Doc(static_cast<std::size_t>(Main->Uncompressed), '\0');
    const auto* Src = reinterpret_cast<const unsigned char*>(B.data() + Main->DataOffset);
    if (Main->Method == 0) std::copy(Src, Src + Main->Compressed, reinterpret_cast<unsigned char*>(Doc.data()));
    else if (!Inflate || !Inflate(Src, static_cast<std::size_t>(Main->Compressed), reinterpret_cast<unsigned char*>(Doc.data()), Doc.size()))
        return Reject(EGeoImportStatus::FormatError, "KMZ-INFLATE", "Could not decompress '" + Main->Name + "' (corrupt data or size mismatch).");
    if (Crc32(reinterpret_cast<const unsigned char*>(Doc.data()), Doc.size()) != Main->Crc)
        return Reject(EGeoImportStatus::FormatError, "KMZ-CRC", "CRC mismatch in '" + Main->Name + "'.");

    FGeoVectorDataset Data = ReadKml(Doc, Options);
    Data.Format = EVectorFormat::Kmz;
    Data.Crs.Evidence = "KMZ entry '" + Main->Name + "': OGC KML 2.2 longitude/latitude on WGS 84";
    for (auto& I : Data.Report.Issues) I.Location = Main->Name + (I.Location.empty() ? "" : ":" + I.Location);
    Data.Metadata.emplace_back("kmz:document", Main->Name);
    for (const auto& E : Entries)
    {
        if (&E == Main) continue;
        Data.EmbeddedResources.push_back(E.Name);
        const bool bKml = EndsWith(Lower(E.Name), ".kml");
        Data.AddIssue(bKml ? ESeverity::Warning : ESeverity::Info, EGeoImportStatus::Ok, bKml ? "KMZ-EXTRA-KML" : "KMZ-RESOURCE",
                      "Embedded entry '" + E.Name + "' (" + std::to_string(E.Uncompressed) + " bytes) is listed but not imported.");
    }
    return Data;
}
}
