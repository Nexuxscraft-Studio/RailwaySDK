#include "ImportCore/XmlReader.h"
#include <cctype>
#include <cstring>

namespace Railway::Geo::Xml
{
namespace
{
using ESeverity = FGeoImportIssue::ESeverity;

bool IsSpace(char C) { return C == ' ' || C == '\t' || C == '\r' || C == '\n'; }
bool IsNameChar(unsigned char C)
{
    return std::isalnum(C) || C == '_' || C == ':' || C == '-' || C == '.' || C >= 0x80;
}

void AppendUtf8(std::string& Out, std::uint32_t Code)
{
    if (Code < 0x80) Out += static_cast<char>(Code);
    else if (Code < 0x800)
    {
        Out += static_cast<char>(0xC0 | (Code >> 6));
        Out += static_cast<char>(0x80 | (Code & 0x3F));
    }
    else if (Code < 0x10000)
    {
        Out += static_cast<char>(0xE0 | (Code >> 12));
        Out += static_cast<char>(0x80 | ((Code >> 6) & 0x3F));
        Out += static_cast<char>(0x80 | (Code & 0x3F));
    }
    else
    {
        Out += static_cast<char>(0xF0 | (Code >> 18));
        Out += static_cast<char>(0x80 | ((Code >> 12) & 0x3F));
        Out += static_cast<char>(0x80 | ((Code >> 6) & 0x3F));
        Out += static_cast<char>(0x80 | (Code & 0x3F));
    }
}

class FParser
{
public:
    FParser(std::string_view In, const FGeoVectorReadLimits& L, FDocument& D, FGeoVectorDataset& R)
        : Src(In), Limits(L), Doc(D), Report(R) {}

    bool Run()
    {
        if (Src.size() >= 3 && static_cast<unsigned char>(Src[0]) == 0xEF &&
            static_cast<unsigned char>(Src[1]) == 0xBB && static_cast<unsigned char>(Src[2]) == 0xBF)
            Pos = 3;
        else if (Src.size() >= 2 && ((static_cast<unsigned char>(Src[0]) == 0xFF && static_cast<unsigned char>(Src[1]) == 0xFE) ||
                                     (static_cast<unsigned char>(Src[0]) == 0xFE && static_cast<unsigned char>(Src[1]) == 0xFF)))
            return Fail(EGeoImportStatus::Unsupported, "XML-ENCODING", "UTF-16 documents are not supported; convert to UTF-8.");
        std::int32_t Current = -1;
        while (Pos < Src.size())
        {
            if (Src[Pos] != '<')
            {
                const std::size_t Start = Pos;
                while (Pos < Src.size() && Src[Pos] != '<') Advance();
                if (!AppendText(Current, Src.substr(Start, Pos - Start), true)) return false;
                continue;
            }
            if (Starts("<?"))
            {
                if (!ProcessingInstruction()) return false;
            }
            else if (Starts("<!--"))
            {
                if (!SkipUntil("-->", "XML-COMMENT")) return false;
            }
            else if (Starts("<![CDATA["))
            {
                if (Current < 0) return Fail(EGeoImportStatus::FormatError, "XML-SYNTAX", "CDATA outside the root element.");
                Pos += 9;
                const std::size_t End = Src.find("]]>", Pos);
                if (End == std::string_view::npos) return Fail(EGeoImportStatus::FormatError, "XML-SYNTAX", "Unterminated CDATA section.");
                const std::string_view Data = Src.substr(Pos, End - Pos);
                CountLines(Data);
                Pos = End + 3;
                if (!AppendText(Current, Data, false)) return false;
            }
            else if (Starts("<!"))
            {
                // DOCTYPE, ENTITY, ELEMENT, ATTLIST, NOTATION: never processed.
                return Fail(EGeoImportStatus::SecurityRejected, "XML-DTD",
                            "Document type declarations and entity definitions are rejected (XXE protection).");
            }
            else if (Starts("</"))
            {
                if (!EndTag(Current)) return false;
            }
            else if (!StartTag(Current)) return false;
        }
        if (Current >= 0) return Fail(EGeoImportStatus::FormatError, "XML-SYNTAX", "Unexpected end of document inside an element.");
        if (Doc.Root < 0) return Fail(EGeoImportStatus::FormatError, "XML-SYNTAX", "No root element.");
        return true;
    }

private:
    std::string_view Src;
    const FGeoVectorReadLimits& Limits;
    FDocument& Doc;
    FGeoVectorDataset& Report;
    std::size_t Pos = 0;
    std::uint32_t Line = 1, Depth = 0;
    bool bLatin1 = false, bRootClosed = false;

    bool Fail(EGeoImportStatus Code, const char* Rule, const std::string& Message)
    {
        Report.AddIssue(ESeverity::Error, Code, Rule, Message, "line " + std::to_string(Line));
        return false;
    }
    bool Starts(const char* Text) const { return Src.substr(Pos, std::strlen(Text)) == Text; }
    void Advance()
    {
        if (Src[Pos] == '\n') ++Line;
        ++Pos;
    }
    void CountLines(std::string_view Data)
    {
        for (char C : Data) if (C == '\n') ++Line;
    }
    void SkipSpace() { while (Pos < Src.size() && IsSpace(Src[Pos])) Advance(); }
    bool SkipUntil(const char* Terminator, const char* Rule)
    {
        const std::size_t End = Src.find(Terminator, Pos);
        if (End == std::string_view::npos) return Fail(EGeoImportStatus::FormatError, Rule, "Unterminated markup.");
        CountLines(Src.substr(Pos, End - Pos));
        Pos = End + std::strlen(Terminator);
        return true;
    }

    bool ProcessingInstruction()
    {
        const std::size_t Start = Pos;
        if (!SkipUntil("?>", "XML-SYNTAX")) return false;
        const std::string_view Body = Src.substr(Start, Pos - Start);
        if (Body.substr(0, 6) == "<?xml " || Body.substr(0, 6) == "<?xml\t" || Body.substr(0, 7) == "<?xml\r\n" || Body.substr(0, 6) == "<?xml\n")
        {
            std::string Lower;
            for (char C : Body) Lower += static_cast<char>(std::tolower(static_cast<unsigned char>(C)));
            const std::size_t Enc = Lower.find("encoding");
            if (Enc != std::string::npos)
            {
                const std::size_t Q = Lower.find_first_of("\"'", Enc);
                const std::size_t E = Q == std::string::npos ? Q : Lower.find(Lower[Q], Q + 1);
                const std::string Name = E == std::string::npos ? std::string() : Lower.substr(Q + 1, E - Q - 1);
                if (Name == "iso-8859-1" || Name == "latin1" || Name == "latin-1") bLatin1 = true;
                else if (Name != "utf-8" && Name != "utf8" && Name != "us-ascii" && Name != "ascii")
                    return Fail(EGeoImportStatus::Unsupported, "XML-ENCODING", "Unsupported XML encoding '" + Name + "'.");
            }
        }
        return true;
    }

    bool Decode(std::string_view Raw, std::string& Out)
    {
        Out.reserve(Out.size() + Raw.size());
        for (std::size_t I = 0; I < Raw.size(); ++I)
        {
            const unsigned char C = static_cast<unsigned char>(Raw[I]);
            if (C != '&')
            {
                if (bLatin1 && C >= 0x80) AppendUtf8(Out, C);
                else Out += static_cast<char>(C);
                if (Out.size() > Limits.MaxStringBytes)
                    return Fail(EGeoImportStatus::LimitExceeded, "XML-LIMIT", "Text exceeds the maximum string length.");
                continue;
            }
            const std::size_t Semi = Raw.find(';', I);
            if (Semi == std::string_view::npos || Semi - I > 12)
                return Fail(EGeoImportStatus::FormatError, "XML-ENTITY", "Malformed entity or character reference.");
            const std::string_view Name = Raw.substr(I + 1, Semi - I - 1);
            if (Name == "lt") Out += '<';
            else if (Name == "gt") Out += '>';
            else if (Name == "amp") Out += '&';
            else if (Name == "quot") Out += '"';
            else if (Name == "apos") Out += '\'';
            else if (!Name.empty() && Name[0] == '#')
            {
                const bool Hex = Name.size() > 1 && (Name[1] == 'x' || Name[1] == 'X');
                const std::string_view Digits = Name.substr(Hex ? 2 : 1);
                if (Digits.empty()) return Fail(EGeoImportStatus::FormatError, "XML-ENTITY", "Empty character reference.");
                std::uint32_t Code = 0;
                for (char D : Digits)
                {
                    int V = -1;
                    if (D >= '0' && D <= '9') V = D - '0';
                    else if (Hex && D >= 'a' && D <= 'f') V = D - 'a' + 10;
                    else if (Hex && D >= 'A' && D <= 'F') V = D - 'A' + 10;
                    if (V < 0) return Fail(EGeoImportStatus::FormatError, "XML-ENTITY", "Invalid character reference.");
                    Code = Code * (Hex ? 16u : 10u) + static_cast<std::uint32_t>(V);
                    if (Code > 0x10FFFF) return Fail(EGeoImportStatus::FormatError, "XML-ENTITY", "Character reference out of range.");
                }
                if (Code == 0 || (Code >= 0xD800 && Code <= 0xDFFF))
                    return Fail(EGeoImportStatus::FormatError, "XML-ENTITY", "Invalid character reference.");
                AppendUtf8(Out, Code);
            }
            else
                return Fail(EGeoImportStatus::SecurityRejected, "XML-ENTITY",
                            "Undefined entity '&" + std::string(Name) + ";' (only predefined entities are allowed).");
            I = Semi;
        }
        return true;
    }

    bool AppendText(std::int32_t Current, std::string_view Raw, bool bDecode)
    {
        if (Current < 0)
        {
            for (char C : Raw)
                if (!IsSpace(C)) return Fail(EGeoImportStatus::FormatError, "XML-SYNTAX", "Character data outside the root element.");
            return true;
        }
        auto& Text = Doc.Nodes[static_cast<std::size_t>(Current)].Text;
        if (bDecode) return Decode(Raw, Text);
        Text.append(Raw);
        if (Text.size() > Limits.MaxStringBytes)
            return Fail(EGeoImportStatus::LimitExceeded, "XML-LIMIT", "Text exceeds the maximum string length.");
        return true;
    }

    bool ReadName(std::string& Out)
    {
        const std::size_t Start = Pos;
        while (Pos < Src.size() && IsNameChar(static_cast<unsigned char>(Src[Pos]))) ++Pos;
        if (Pos == Start || std::isdigit(static_cast<unsigned char>(Src[Start])) || Src[Start] == '-' || Src[Start] == '.')
            return Fail(EGeoImportStatus::FormatError, "XML-SYNTAX", "Invalid element or attribute name.");
        Out.assign(Src.substr(Start, Pos - Start));
        return true;
    }

    bool StartTag(std::int32_t& Current)
    {
        ++Pos;
        FNode Node;
        Node.Line = Line;
        if (!ReadName(Node.Name)) return false;
        for (;;)
        {
            SkipSpace();
            if (Pos >= Src.size()) return Fail(EGeoImportStatus::FormatError, "XML-SYNTAX", "Unterminated start tag.");
            if (Src[Pos] == '>' || Starts("/>")) break;
            std::string Key, Value;
            if (!ReadName(Key)) return false;
            SkipSpace();
            if (Pos >= Src.size() || Src[Pos] != '=') return Fail(EGeoImportStatus::FormatError, "XML-SYNTAX", "Expected '=' after attribute name.");
            ++Pos;
            SkipSpace();
            if (Pos >= Src.size() || (Src[Pos] != '"' && Src[Pos] != '\''))
                return Fail(EGeoImportStatus::FormatError, "XML-SYNTAX", "Attribute value must be quoted.");
            const char Quote = Src[Pos++];
            const std::size_t End = Src.find(Quote, Pos);
            if (End == std::string_view::npos) return Fail(EGeoImportStatus::FormatError, "XML-SYNTAX", "Unterminated attribute value.");
            const std::string_view Raw = Src.substr(Pos, End - Pos);
            if (Raw.find('<') != std::string_view::npos) return Fail(EGeoImportStatus::FormatError, "XML-SYNTAX", "'<' in attribute value.");
            CountLines(Raw);
            if (!Decode(Raw, Value)) return false;
            Pos = End + 1;
            for (const auto& A : Node.Attributes)
                if (A.first == Key) return Fail(EGeoImportStatus::FormatError, "XML-SYNTAX", "Duplicate attribute '" + Key + "'.");
            Node.Attributes.emplace_back(std::move(Key), std::move(Value));
        }
        const bool bEmpty = Src[Pos] == '/';
        Pos += bEmpty ? 2 : 1;
        if (Current < 0 && (Doc.Root >= 0 || bRootClosed))
            return Fail(EGeoImportStatus::FormatError, "XML-SYNTAX", "More than one root element.");
        if (Doc.Nodes.size() >= Limits.MaxXmlElements)
            return Fail(EGeoImportStatus::LimitExceeded, "XML-LIMIT", "Element count exceeds the configured limit.");
        if (Depth + 1 > Limits.MaxXmlDepth)
            return Fail(EGeoImportStatus::LimitExceeded, "XML-LIMIT", "Element nesting exceeds the configured depth.");
        const auto Index = static_cast<std::int32_t>(Doc.Nodes.size());
        Node.Parent = Current;
        Doc.Nodes.push_back(std::move(Node));
        if (Current >= 0)
        {
            auto& P = Doc.Nodes[static_cast<std::size_t>(Current)];
            if (P.LastChild >= 0) Doc.Nodes[static_cast<std::size_t>(P.LastChild)].NextSibling = Index;
            else P.FirstChild = Index;
            P.LastChild = Index;
        }
        else Doc.Root = Index;
        if (bEmpty)
        {
            if (Current < 0) bRootClosed = true;
            return true;
        }
        Current = Index;
        ++Depth;
        return true;
    }

    bool EndTag(std::int32_t& Current)
    {
        Pos += 2;
        std::string Name;
        if (!ReadName(Name)) return false;
        SkipSpace();
        if (Pos >= Src.size() || Src[Pos] != '>') return Fail(EGeoImportStatus::FormatError, "XML-SYNTAX", "Malformed end tag.");
        ++Pos;
        if (Current < 0 || Doc.Nodes[static_cast<std::size_t>(Current)].Name != Name)
            return Fail(EGeoImportStatus::FormatError, "XML-SYNTAX", "Mismatched end tag </" + Name + ">.");
        Current = Doc.Nodes[static_cast<std::size_t>(Current)].Parent;
        --Depth;
        if (Current < 0) bRootClosed = true;
        return true;
    }
};
}

std::string Trim(std::string_view Text)
{
    std::size_t B = 0, E = Text.size();
    while (B < E && IsSpace(Text[B])) ++B;
    while (E > B && IsSpace(Text[E - 1])) --E;
    return std::string(Text.substr(B, E - B));
}

std::string_view FDocument::LocalName(std::int32_t I) const
{
    const std::string& N = (*this)[I].Name;
    const std::size_t Colon = N.rfind(':');
    return Colon == std::string::npos ? std::string_view(N) : std::string_view(N).substr(Colon + 1);
}

std::string_view FDocument::Prefix(std::int32_t I) const
{
    const std::string& N = (*this)[I].Name;
    const std::size_t Colon = N.rfind(':');
    return Colon == std::string::npos ? std::string_view() : std::string_view(N).substr(0, Colon);
}

const std::string* FDocument::Attribute(std::int32_t I, std::string_view Name) const
{
    for (const auto& A : (*this)[I].Attributes)
    {
        const std::size_t Colon = A.first.rfind(':');
        const std::string_view Local = Colon == std::string::npos ? std::string_view(A.first) : std::string_view(A.first).substr(Colon + 1);
        if (A.first == Name || (Local == Name && A.first.rfind("xmlns", 0) != 0)) return &A.second;
    }
    return nullptr;
}

std::int32_t FDocument::Child(std::int32_t I, std::string_view Name) const
{
    for (std::int32_t C = (*this)[I].FirstChild; C >= 0; C = (*this)[C].NextSibling)
        if (LocalName(C) == Name) return C;
    return -1;
}

std::vector<std::int32_t> FDocument::Children(std::int32_t I, std::string_view Name) const
{
    std::vector<std::int32_t> Out;
    for (std::int32_t C = (*this)[I].FirstChild; C >= 0; C = (*this)[C].NextSibling)
        if (LocalName(C) == Name) Out.push_back(C);
    return Out;
}

std::string FDocument::ChildText(std::int32_t I, std::string_view Name) const
{
    const std::int32_t C = Child(I, Name);
    return C < 0 ? std::string() : Trim((*this)[C].Text);
}

std::string FDocument::NamespaceOf(std::int32_t I) const
{
    const std::string_view P = Prefix(I);
    const std::string Key = P.empty() ? std::string("xmlns") : "xmlns:" + std::string(P);
    for (std::int32_t N = I; N >= 0; N = (*this)[N].Parent)
        for (const auto& A : (*this)[N].Attributes)
            if (A.first == Key) return A.second;
    return {};
}

bool Parse(std::string_view Bytes, const FGeoVectorReadLimits& Limits, FDocument& Out, FGeoVectorDataset& Report)
{
    Out = {};
    if (Bytes.size() > Limits.MaxFileBytes)
    {
        Report.AddIssue(FGeoImportIssue::ESeverity::Error, EGeoImportStatus::LimitExceeded, "XML-LIMIT",
                        "Document exceeds the maximum file size.");
        return false;
    }
    FParser Parser(Bytes, Limits, Out, Report);
    return Parser.Run();
}
}
