#include "ImportCore/VectorReaders.h"
#include "ImportCore/VectorGeometry.h"
#include "ImportCore/VectorBuild.h"
#include <cctype>
#include <map>

namespace Railway::Geo
{
namespace
{
using ESeverity = FGeoImportIssue::ESeverity;

std::string TrimField(std::string_view Text)
{
    std::size_t B = 0, E = Text.size();
    while (B < E && (Text[B] == ' ' || Text[B] == '\t')) ++B;
    while (E > B && (Text[E - 1] == ' ' || Text[E - 1] == '\t')) --E;
    return std::string(Text.substr(B, E - B));
}

struct FRow
{
    std::vector<std::string> Fields;
    std::uint32_t Line = 0;
};

// RFC 4180 tokenizer with a configurable delimiter. Quoted fields may contain
// delimiters, doubled quotes and line breaks.
bool Tokenize(std::string_view Src, char Delimiter, const FGeoVectorReadLimits& L, std::vector<FRow>& Rows, FGeoVectorDataset& Data)
{
    std::size_t P = 0;
    if (Src.size() >= 3 && static_cast<unsigned char>(Src[0]) == 0xEF && static_cast<unsigned char>(Src[1]) == 0xBB &&
        static_cast<unsigned char>(Src[2]) == 0xBF)
        P = 3;
    std::uint32_t Line = 1;
    FRow Row;
    Row.Line = Line;
    std::string Field;
    bool bQuoted = false, bWasQuoted = false, bAny = false;
    auto EndField = [&] { Row.Fields.push_back(bWasQuoted ? Field : TrimField(Field)); Field.clear(); bWasQuoted = false; };
    auto EndRow = [&]
    {
        EndField();
        const bool bBlank = Row.Fields.size() == 1 && Row.Fields[0].empty();
        if (!bBlank) Rows.push_back(std::move(Row));
        Row = {};
        Row.Line = Line;
    };
    for (; P < Src.size(); ++P)
    {
        const char C = Src[P];
        bAny = true;
        if (Field.size() > L.MaxStringBytes)
        {
            Data.AddIssue(ESeverity::Error, EGeoImportStatus::LimitExceeded, "CSV-LIMIT", "Field exceeds the maximum string length.", Detail::LineLocation(Line));
            return false;
        }
        if (bQuoted)
        {
            if (C == '"')
            {
                if (P + 1 < Src.size() && Src[P + 1] == '"') { Field += '"'; ++P; }
                else bQuoted = false;
            }
            else
            {
                if (C == '\n') ++Line;
                Field += C;
            }
            continue;
        }
        if (C == '"')
        {
            if (!TrimField(Field).empty())
            {
                Data.AddIssue(ESeverity::Error, EGeoImportStatus::FormatError, "CSV-QUOTE", "Quote inside an unquoted field.", Detail::LineLocation(Line));
                return false;
            }
            Field.clear();
            bQuoted = bWasQuoted = true;
        }
        else if (C == Delimiter) EndField();
        else if (C == '\r' && P + 1 < Src.size() && Src[P + 1] == '\n') continue;
        else if (C == '\n' || C == '\r') { ++Line; EndRow(); }
        else
        {
            if (bWasQuoted && C != ' ' && C != '\t')
            {
                Data.AddIssue(ESeverity::Error, EGeoImportStatus::FormatError, "CSV-QUOTE", "Text after a closing quote.", Detail::LineLocation(Line));
                return false;
            }
            if (!bWasQuoted) Field += C;
        }
    }
    if (bQuoted)
    {
        Data.AddIssue(ESeverity::Error, EGeoImportStatus::FormatError, "CSV-QUOTE", "Unterminated quoted field.", Detail::LineLocation(Line));
        return false;
    }
    if (bAny && (!Field.empty() || !Row.Fields.empty() || bWasQuoted)) EndRow();
    return true;
}
}

FGeoVectorDataset ReadCsv(std::string_view Bytes, const FGeoVectorReadOptions& Options)
{
    FGeoVectorDataset Data;
    Data.Format = EVectorFormat::Csv;
    const auto& O = Options.Csv;
    Data.Crs = {"", "", false, O.bGeographic, "CSV carries no CRS; it must be assigned explicitly"};
    auto Fail = [&](EGeoImportStatus Code, const char* Rule, const std::string& Message, const std::string& Location = {})
    {
        Data.AddIssue(ESeverity::Error, Code, Rule, Message, Location);
        return Data;
    };
    if (Bytes.size() > Options.Limits.MaxFileBytes) return Fail(EGeoImportStatus::LimitExceeded, "CSV-LIMIT", "CSV exceeds the maximum file size.");
    if (O.Delimiter == '"' || O.Delimiter == '\n' || O.Delimiter == '\r' || O.Delimiter == '\0' ||
        (O.DecimalSeparator != '.' && O.DecimalSeparator != ',') || O.DecimalSeparator == O.Delimiter)
        return Fail(EGeoImportStatus::FormatError, "CSV-OPTIONS", "Invalid delimiter/decimal separator combination.");
    if (O.XColumn.empty() || O.YColumn.empty() || (O.bHasHeight && O.ZColumn.empty()) || (O.bLinesById && O.IdColumn.empty()))
        return Fail(EGeoImportStatus::FormatError, "CSV-MAPPING", "Column mapping incomplete (X, Y, Z when heights are read, Id for lines).");
    std::vector<FRow> Rows;
    if (!Tokenize(Bytes, O.Delimiter, Options.Limits, Rows, Data)) return Data;
    if (Rows.empty() || (O.bHasHeader && Rows.size() < 2)) return Fail(EGeoImportStatus::FormatError, "VEC-NO-FEATURES", "The CSV has no data rows.");

    std::vector<std::string> Header;
    const std::size_t Width = Rows[0].Fields.size();
    if (O.bHasHeader)
    {
        Header = Rows[0].Fields;
        for (std::size_t I = 0; I < Header.size(); ++I)
            for (std::size_t J = 0; J < I; ++J)
                if (!Header[I].empty() && Header[I] == Header[J])
                    return Fail(EGeoImportStatus::FormatError, "CSV-HEADER", "Duplicate column name '" + Header[I] + "'.", Detail::LineLocation(Rows[0].Line));
    }
    auto Column = [&](const std::string& Spec) -> long long
    {
        if (Spec.empty()) return -1;
        if (Spec[0] == '#')
        {
            const std::string Digits = Spec.substr(1);
            if (Digits.empty() || Digits.size() > 6 || Digits.find_first_not_of("0123456789") != std::string::npos) return -2;
            const long long Index = std::stoll(Digits) - 1;
            return Index >= 0 && static_cast<std::size_t>(Index) < Width ? Index : -2;
        }
        for (std::size_t I = 0; I < Header.size(); ++I)
        {
            std::string A = Header[I], B = Spec;
            for (char& C : A) C = static_cast<char>(std::tolower(static_cast<unsigned char>(C)));
            for (char& C : B) C = static_cast<char>(std::tolower(static_cast<unsigned char>(C)));
            if (A == B) return static_cast<long long>(I);
        }
        return -2;
    };
    const long long X = Column(O.XColumn), Y = Column(O.YColumn);
    const long long Z = O.bHasHeight ? Column(O.ZColumn) : -1, Id = Column(O.IdColumn), Name = Column(O.NameColumn);
    for (const auto& [Spec, Index] : {std::pair{O.XColumn, X}, {O.YColumn, Y}, {O.ZColumn, Z}, {O.IdColumn, Id}, {O.NameColumn, Name}})
        if (Index == -2) return Fail(EGeoImportStatus::FormatError, "CSV-MAPPING", "Column '" + Spec + "' not found.");
    if (X == Y) return Fail(EGeoImportStatus::FormatError, "CSV-MAPPING", "X and Y must be different columns.");

    auto Number = [&](const std::string& Raw, double& Out)
    {
        std::string T = Raw;
        if (O.DecimalSeparator == ',')
        {
            if (T.find('.') != std::string::npos) return false; // no thousands separators
            for (char& C : T) if (C == ',') C = '.';
        }
        return Detail::ParseNumber(T, Out);
    };

    std::map<std::string, std::size_t> LineIndex;
    for (std::size_t R = O.bHasHeader ? 1 : 0; R < Rows.size(); ++R)
    {
        const FRow& Row = Rows[R];
        const std::string Where = Detail::LineLocation(Row.Line);
        std::string Problem, Rule;
        double VX = 0, VY = 0, VZ = 0;
        bool bZ = false;
        if (Row.Fields.size() != Width) { Rule = "CSV-ROW"; Problem = "Row has " + std::to_string(Row.Fields.size()) + " fields, expected " + std::to_string(Width) + "."; }
        else if (Row.Fields[X].empty() || Row.Fields[Y].empty()) { Rule = "CSV-MISSING-COORD"; Problem = "Missing X or Y value."; }
        else if (!Number(Row.Fields[X], VX) || !Number(Row.Fields[Y], VY)) { Rule = "CSV-NUMBER"; Problem = "X or Y is not a number."; }
        else if (Z >= 0 && !Row.Fields[Z].empty())
        {
            if (!Number(Row.Fields[Z], VZ)) { Rule = "CSV-NUMBER"; Problem = "Z is not a number."; }
            else bZ = true;
        }
        if (Problem.empty() && O.bLinesById && Row.Fields[Id].empty()) { Rule = "CSV-MISSING-ID"; Problem = "Line rows need an id."; }
        if (!Problem.empty())
        {
            if (Options.bSkipInvalidFeatures)
            {
                Data.AddIssue(ESeverity::Warning, EGeoImportStatus::Ok, Rule + "-SKIPPED", Problem + " Row skipped.", Where);
                continue;
            }
            return Fail(EGeoImportStatus::FormatError, Rule.c_str(), Problem, Where);
        }
        FGeoVectorCoord C{VX, VY, bZ ? std::optional<double>(VZ) : std::nullopt};
        const std::string RowId = Id >= 0 ? Row.Fields[Id] : std::string();
        if (O.bLinesById)
        {
            auto It = LineIndex.find(RowId);
            if (It == LineIndex.end())
            {
                FGeoVectorFeature F;
                F.Id = F.SourceId = RowId;
                F.Kind = EVectorGeometryKind::LineString;
                F.Location = Where;
                if (Name >= 0) F.Name = Row.Fields[Name];
                F.Parts.push_back({EVectorPartType::LineString, {FGeoVectorRing{}}});
                for (std::size_t I = 0; I < Row.Fields.size(); ++I)
                    if (static_cast<long long>(I) != X && static_cast<long long>(I) != Y && static_cast<long long>(I) != Z)
                        F.Attributes.emplace_back(Header.empty() ? "#" + std::to_string(I + 1) : Header[I], Row.Fields[I]);
                It = LineIndex.emplace(RowId, Data.Features.size()).first;
                Data.Features.push_back(std::move(F));
            }
            Data.Features[It->second].Parts[0].Rings[0].Coords.push_back(C);
            continue;
        }
        FGeoVectorFeature F;
        F.SourceId = RowId;
        F.Id = RowId.empty() ? "row" + std::to_string(Row.Line) : RowId;
        F.Kind = EVectorGeometryKind::Point;
        F.Location = Where;
        if (Name >= 0) F.Name = Row.Fields[Name];
        for (std::size_t I = 0; I < Row.Fields.size(); ++I)
            if (static_cast<long long>(I) != X && static_cast<long long>(I) != Y && static_cast<long long>(I) != Z)
                F.Attributes.emplace_back(Header.empty() ? "#" + std::to_string(I + 1) : Header[I], Row.Fields[I]);
        F.Parts.push_back({EVectorPartType::Point, {FGeoVectorRing{{C}, {}}}});
        Data.Features.push_back(std::move(F));
    }
    for (auto& F : Data.Features)
        if (Detail::AnyHeight(F)) F.HeightMode = EVectorHeightMode::AssignedVerticalCrs;
    if (Data.HasErrors()) return Data;
    ValidateVectorDataset(Data, Options);
    return Data;
}
}
