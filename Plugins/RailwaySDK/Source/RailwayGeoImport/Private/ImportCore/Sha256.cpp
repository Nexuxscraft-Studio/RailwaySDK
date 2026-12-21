#include "ImportCore/VectorReaders.h"
#include <array>
#include <cstdint>

namespace Railway::Geo
{
namespace
{
constexpr std::uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

std::uint32_t Rotr(std::uint32_t X, int N) { return (X >> N) | (X << (32 - N)); }

void Block(std::array<std::uint32_t, 8>& H, const unsigned char* P)
{
    std::uint32_t W[64];
    for (int I = 0; I < 16; ++I)
        W[I] = (std::uint32_t(P[4 * I]) << 24) | (std::uint32_t(P[4 * I + 1]) << 16) | (std::uint32_t(P[4 * I + 2]) << 8) | P[4 * I + 3];
    for (int I = 16; I < 64; ++I)
    {
        const std::uint32_t S0 = Rotr(W[I - 15], 7) ^ Rotr(W[I - 15], 18) ^ (W[I - 15] >> 3);
        const std::uint32_t S1 = Rotr(W[I - 2], 17) ^ Rotr(W[I - 2], 19) ^ (W[I - 2] >> 10);
        W[I] = W[I - 16] + S0 + W[I - 7] + S1;
    }
    std::uint32_t A = H[0], B = H[1], C = H[2], D = H[3], E = H[4], F = H[5], G = H[6], Hh = H[7];
    for (int I = 0; I < 64; ++I)
    {
        const std::uint32_t T1 = Hh + (Rotr(E, 6) ^ Rotr(E, 11) ^ Rotr(E, 25)) + ((E & F) ^ (~E & G)) + K[I] + W[I];
        const std::uint32_t T2 = (Rotr(A, 2) ^ Rotr(A, 13) ^ Rotr(A, 22)) + ((A & B) ^ (A & C) ^ (B & C));
        Hh = G; G = F; F = E; E = D + T1; D = C; C = B; B = A; A = T1 + T2;
    }
    H[0] += A; H[1] += B; H[2] += C; H[3] += D; H[4] += E; H[5] += F; H[6] += G; H[7] += Hh;
}
}

std::string Sha256Hex(std::string_view Bytes)
{
    std::array<std::uint32_t, 8> H = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                      0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    const auto* Data = reinterpret_cast<const unsigned char*>(Bytes.data());
    const std::size_t Size = Bytes.size();
    std::size_t I = 0;
    for (; I + 64 <= Size; I += 64) Block(H, Data + I);
    unsigned char Tail[128] = {};
    const std::size_t Rest = Size - I;
    for (std::size_t J = 0; J < Rest; ++J) Tail[J] = Data[I + J];
    Tail[Rest] = 0x80;
    const std::size_t Blocks = Rest + 9 > 64 ? 2 : 1;
    const std::uint64_t Bits = static_cast<std::uint64_t>(Size) * 8;
    for (int J = 0; J < 8; ++J) Tail[Blocks * 64 - 1 - J] = static_cast<unsigned char>(Bits >> (8 * J));
    for (std::size_t J = 0; J < Blocks; ++J) Block(H, Tail + 64 * J);
    static const char* Digits = "0123456789abcdef";
    std::string Out;
    Out.reserve(64);
    for (std::uint32_t V : H)
        for (int S = 28; S >= 0; S -= 4) Out += Digits[(V >> S) & 0xF];
    return Out;
}
}
