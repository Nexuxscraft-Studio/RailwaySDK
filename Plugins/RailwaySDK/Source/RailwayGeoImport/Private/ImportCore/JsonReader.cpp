#include "ImportCore/JsonReader.h"
#include <charconv>
#include <cmath>
#include <cstdio>

namespace Railway::Geo::Json
{
namespace
{
class FParser
{
public:
    FParser(std::string_view In, const FGeoVectorReadLimits& L, FGeoVectorDataset& R) : Src(In), Limits(L), Report(R) {}

    bool Run(FValue& Out)
    {
        if (Src.size() >= 3 && static_cast<unsigned char>(Src[0]) == 0xEF &&
            static_cast<unsigned char>(Src[1]) == 0xBB && static_cast<unsigned char>(Src[2]) == 0xBF)
            Pos = 3;
        SkipSpace();
        if (!Value(Out, 0)) return false;
        SkipSpace();
        if (Pos != Src.size()) return Fail("Unexpected data after the JSON value.");
        return true;
    }

private:
    std::string_view Src;
    const FGeoVectorReadLimits& Limits;
    FGeoVectorDataset& Report;
    std::size_t Pos = 0;
    std::uint32_t Line = 1;
    std::uint64_t Values = 0;

    bool Fail(const std::string& Message, EGeoImportStatus Code = EGeoImportStatus::FormatError)
    {
        Report.AddIssue(FGeoImportIssue::ESeverity::Error, Code, Code == EGeoImportStatus::LimitExceeded ? "JSON-LIMIT" : "JSON-SYNTAX",
                        Message, "line " + std::to_string(Line));
        return false;
    }
    void SkipSpace()
    {
        while (Pos < Src.size() && (Src[Pos] == ' ' || Src[Pos] == '\t' || Src[Pos] == '\r' || Src[Pos] == '\n'))
        {
            if (Src[Pos] == '\n') ++Line;
            ++Pos;
        }
    }
    bool Literal(const char* Text, std::size_t Size)
    {
        if (Src.substr(Pos, Size) != std::string_view(Text, Size)) return Fail("Invalid literal.");
        Pos += Size;
        return true;
    }

    bool Value(FValue& Out, std::uint32_t Depth)
    {
        if (Depth > Limits.MaxJsonDepth) return Fail("JSON nesting exceeds the configured depth.", EGeoImportStatus::LimitExceeded);
        if (++Values > Limits.MaxXmlElements) return Fail("JSON value count exceeds the configured limit.", EGeoImportStatus::LimitExceeded);
        if (Pos >= Src.size()) return Fail("Unexpected end of JSON.");
        Out.Line = Line;
        switch (Src[Pos])
        {
            case '{': return Object(Out, Depth);
            case '[': return Array(Out, Depth);
            case '"': Out.Type = EType::String; return String(Out.String);
            case 't': Out.Type = EType::Bool; Out.Bool = true; return Literal("true", 4);
            case 'f': Out.Type = EType::Bool; Out.Bool = false; return Literal("false", 5);
            case 'n': Out.Type = EType::Null; return Literal("null", 4);
            default: return Number(Out);
        }
    }

    bool Object(FValue& Out, std::uint32_t Depth)
    {
        Out.Type = EType::Object;
        ++Pos;
        SkipSpace();
        if (Pos < Src.size() && Src[Pos] == '}') { ++Pos; return true; }
        for (;;)
        {
            SkipSpace();
            if (Pos >= Src.size() || Src[Pos] != '"') return Fail("Expected an object key.");
            std::string Key;
            if (!String(Key)) return false;
            SkipSpace();
            if (Pos >= Src.size() || Src[Pos] != ':') return Fail("Expected ':' after an object key.");
            ++Pos;
            SkipSpace();
            FValue Item;
            if (!Value(Item, Depth + 1)) return false;
            Out.Members.emplace_back(std::move(Key), std::move(Item));
            SkipSpace();
            if (Pos < Src.size() && Src[Pos] == ',') { ++Pos; continue; }
            if (Pos < Src.size() && Src[Pos] == '}') { ++Pos; return true; }
            return Fail("Expected ',' or '}' in object.");
        }
    }

    bool Array(FValue& Out, std::uint32_t Depth)
    {
        Out.Type = EType::Array;
        ++Pos;
        SkipSpace();
        if (Pos < Src.size() && Src[Pos] == ']') { ++Pos; return true; }
        for (;;)
        {
            SkipSpace();
            FValue Item;
            if (!Value(Item, Depth + 1)) return false;
            Out.Items.push_back(std::move(Item));
            SkipSpace();
            if (Pos < Src.size() && Src[Pos] == ',') { ++Pos; continue; }
            if (Pos < Src.size() && Src[Pos] == ']') { ++Pos; return true; }
            return Fail("Expected ',' or ']' in array.");
        }
    }

    static int Hex(char C)
    {
        if (C >= '0' && C <= '9') return C - '0';
        if (C >= 'a' && C <= 'f') return C - 'a' + 10;
        if (C >= 'A' && C <= 'F') return C - 'A' + 10;
        return -1;
    }
    bool Hex4(std::uint32_t& Code)
    {
        if (Pos + 4 > Src.size()) return Fail("Truncated \\u escape.");
        Code = 0;
        for (int I = 0; I < 4; ++I)
        {
            const int V = Hex(Src[Pos++]);
            if (V < 0) return Fail("Invalid \\u escape.");
            Code = Code * 16 + static_cast<std::uint32_t>(V);
        }
        return true;
    }
    static void Utf8(std::string& Out, std::uint32_t Code)
    {
        if (Code < 0x80) Out += static_cast<char>(Code);
        else if (Code < 0x800) { Out += static_cast<char>(0xC0 | (Code >> 6)); Out += static_cast<char>(0x80 | (Code & 0x3F)); }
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

    bool String(std::string& Out)
    {
        ++Pos;
        for (;;)
        {
            if (Pos >= Src.size()) return Fail("Unterminated string.");
            const unsigned char C = static_cast<unsigned char>(Src[Pos++]);
            if (C == '"') return true;
            if (C < 0x20) return Fail("Control character in string.");
            if (Out.size() >= Limits.MaxStringBytes) return Fail("String exceeds the maximum length.", EGeoImportStatus::LimitExceeded);
            if (C != '\\') { Out += static_cast<char>(C); continue; }
            if (Pos >= Src.size()) return Fail("Truncated escape.");
            const char E = Src[Pos++];
            switch (E)
            {
                case '"': Out += '"'; break;
                case '\\': Out += '\\'; break;
                case '/': Out += '/'; break;
                case 'b': Out += '\b'; break;
                case 'f': Out += '\f'; break;
                case 'n': Out += '\n'; break;
                case 'r': Out += '\r'; break;
                case 't': Out += '\t'; break;
                case 'u':
                {
                    std::uint32_t Code;
                    if (!Hex4(Code)) return false;
                    if (Code >= 0xD800 && Code <= 0xDBFF)
                    {
                        std::uint32_t Low;
                        if (Src.substr(Pos, 2) != "\\u") return Fail("Unpaired surrogate.");
                        Pos += 2;
                        if (!Hex4(Low) || Low < 0xDC00 || Low > 0xDFFF) return Fail("Unpaired surrogate.");
                        Code = 0x10000 + ((Code - 0xD800) << 10) + (Low - 0xDC00);
                    }
                    else if (Code >= 0xDC00 && Code <= 0xDFFF) return Fail("Unpaired surrogate.");
                    if (Code == 0) return Fail("NUL character in string.");
                    Utf8(Out, Code);
                    break;
                }
                default: return Fail("Invalid escape sequence.");
            }
        }
    }

    bool Number(FValue& Out)
    {
        const std::size_t Start = Pos;
        if (Pos < Src.size() && Src[Pos] == '-') ++Pos;
        if (Pos >= Src.size() || !(Src[Pos] >= '0' && Src[Pos] <= '9')) return Fail("Invalid value.");
        if (Src[Pos] == '0') ++Pos;
        else while (Pos < Src.size() && Src[Pos] >= '0' && Src[Pos] <= '9') ++Pos;
        if (Pos < Src.size() && Src[Pos] == '.')
        {
            ++Pos;
            if (Pos >= Src.size() || !(Src[Pos] >= '0' && Src[Pos] <= '9')) return Fail("Invalid number.");
            while (Pos < Src.size() && Src[Pos] >= '0' && Src[Pos] <= '9') ++Pos;
        }
        if (Pos < Src.size() && (Src[Pos] == 'e' || Src[Pos] == 'E'))
        {
            ++Pos;
            if (Pos < Src.size() && (Src[Pos] == '+' || Src[Pos] == '-')) ++Pos;
            if (Pos >= Src.size() || !(Src[Pos] >= '0' && Src[Pos] <= '9')) return Fail("Invalid number.");
            while (Pos < Src.size() && Src[Pos] >= '0' && Src[Pos] <= '9') ++Pos;
        }
        Out.Type = EType::Number;
        Out.String.assign(Src.substr(Start, Pos - Start));
        const auto R = std::from_chars(Src.data() + Start, Src.data() + Pos, Out.Number);
        // Overflow is reported as a non-finite number to the geometry validator.
        if (R.ec == std::errc::result_out_of_range) Out.Number = HUGE_VAL;
        else if (R.ec != std::errc()) return Fail("Invalid number.");
        return true;
    }
};

void Escape(const std::string& In, std::string& Out)
{
    Out += '"';
    for (unsigned char C : In)
    {
        if (C == '"') Out += "\\\"";
        else if (C == '\\') Out += "\\\\";
        else if (C < 0x20)
        {
            char Buffer[8];
            std::snprintf(Buffer, sizeof Buffer, "\\u%04x", C);
            Out += Buffer;
        }
        else Out += static_cast<char>(C);
    }
    Out += '"';
}

void Write(const FValue& V, std::string& Out)
{
    switch (V.Type)
    {
        case EType::Null: Out += "null"; break;
        case EType::Bool: Out += V.Bool ? "true" : "false"; break;
        case EType::Number: Out += V.String; break;
        case EType::String: Escape(V.String, Out); break;
        case EType::Array:
            Out += '[';
            for (std::size_t I = 0; I < V.Items.size(); ++I) { if (I) Out += ','; Write(V.Items[I], Out); }
            Out += ']';
            break;
        case EType::Object:
            Out += '{';
            for (std::size_t I = 0; I < V.Members.size(); ++I)
            {
                if (I) Out += ',';
                Escape(V.Members[I].first, Out);
                Out += ':';
                Write(V.Members[I].second, Out);
            }
            Out += '}';
            break;
    }
}
}

const FValue* FValue::Find(std::string_view Key) const
{
    for (const auto& M : Members) if (M.first == Key) return &M.second;
    return nullptr;
}

std::size_t FValue::Count(std::string_view Key) const
{
    std::size_t N = 0;
    for (const auto& M : Members) N += M.first == Key;
    return N;
}

bool Parse(std::string_view Bytes, const FGeoVectorReadLimits& Limits, FValue& Out, FGeoVectorDataset& Report)
{
    Out = {};
    if (Bytes.size() > Limits.MaxFileBytes)
    {
        Report.AddIssue(FGeoImportIssue::ESeverity::Error, EGeoImportStatus::LimitExceeded, "JSON-LIMIT",
                        "Document exceeds the maximum file size.");
        return false;
    }
    FParser Parser(Bytes, Limits, Report);
    return Parser.Run(Out);
}

std::string Serialize(const FValue& Value)
{
    std::string Out;
    Write(Value, Out);
    return Out;
}
}
