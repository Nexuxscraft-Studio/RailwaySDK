#pragma once
// Minimal non-validating XML 1.0 reader for KML and GPX. Rejects any document
// type declaration (no internal or external entities, XXE-safe), resolves only
// the five predefined entities and character references, never opens files or
// URLs and enforces depth, element and string limits.
#include "ImportCore/VectorTypes.h"
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Railway::Geo::Xml
{
struct FNode
{
    std::string Name;                                        // qualified name as written
    std::vector<std::pair<std::string, std::string>> Attributes;
    std::string Text;                                        // concatenated direct character data
    std::int32_t Parent = -1, FirstChild = -1, LastChild = -1, NextSibling = -1;
    std::uint32_t Line = 0;
};

struct FDocument
{
    std::vector<FNode> Nodes;
    std::int32_t Root = -1;

    const FNode& operator[](std::int32_t I) const { return Nodes[static_cast<std::size_t>(I)]; }
    std::string_view LocalName(std::int32_t I) const;
    std::string_view Prefix(std::int32_t I) const;
    const std::string* Attribute(std::int32_t I, std::string_view Name) const;
    std::int32_t Child(std::int32_t I, std::string_view LocalName) const;        // first match or -1
    std::vector<std::int32_t> Children(std::int32_t I, std::string_view LocalName) const;
    std::string ChildText(std::int32_t I, std::string_view LocalName) const;     // trimmed, empty if absent
    // Namespace URI bound to the node's prefix (default namespace when unprefixed).
    std::string NamespaceOf(std::int32_t I) const;
};

// Parses Bytes; on failure adds an Error to Report and returns false.
bool Parse(std::string_view Bytes, const FGeoVectorReadLimits& Limits, FDocument& Out, FGeoVectorDataset& Report);

std::string Trim(std::string_view Text);
}
