#pragma once
// Engine-free readers for KML, KMZ, GeoJSON, GPX and CSV. Every reader treats
// its input as hostile: bounded sizes, no DTD/entity expansion, no network or
// file access beyond the supplied bytes, no automatic repair of geometry.
#include "ImportCore/VectorTypes.h"
#include <cstddef>
#include <functional>
#include <string_view>

namespace Railway::Geo
{
// Raw DEFLATE (RFC 1951) into a buffer of exactly OutputSize bytes. Returns false
// on corrupt data or a size mismatch. Supplied by the caller (UE: zlib via
// FCompression; standalone tests: zlib) so ImportCore stays dependency-free.
using FInflateRaw = std::function<bool(const unsigned char* Input, std::size_t InputSize,
                                       unsigned char* Output, std::size_t OutputSize)>;

EVectorFormat DetectVectorFormat(std::string_view FirstBytes, std::string_view FileExtension);

FGeoVectorDataset ReadKml(std::string_view Bytes, const FGeoVectorReadOptions& Options);
FGeoVectorDataset ReadKmz(std::string_view Bytes, const FGeoVectorReadOptions& Options, const FInflateRaw& Inflate);
FGeoVectorDataset ReadGeoJson(std::string_view Bytes, const FGeoVectorReadOptions& Options);
FGeoVectorDataset ReadGpx(std::string_view Bytes, const FGeoVectorReadOptions& Options);
FGeoVectorDataset ReadCsv(std::string_view Bytes, const FGeoVectorReadOptions& Options);

// Dispatches by format; Unknown yields FormatError.
FGeoVectorDataset ReadVector(EVectorFormat Format, std::string_view Bytes, const FGeoVectorReadOptions& Options,
                          const FInflateRaw& Inflate);

// Lowercase hexadecimal SHA-256 (FIPS 180-4) of the bytes.
std::string Sha256Hex(std::string_view Bytes);
}
