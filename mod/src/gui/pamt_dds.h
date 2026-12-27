#pragma once

#include <cstdint>
#include <cstring>
#include <vector>

// Pure, header-only PAMT/LZ4 DDS payload helpers shared between icons.cpp and
// ml_tests so unit tests exercise the exact production decoder and bounds checks.
namespace ml::gui::pamt
{
    inline constexpr uint32_t kDdsHeaderSize  = 128u;
    inline constexpr uint32_t kMaxDdsOrigSize = 16u * 1024u * 1024u; // 16 MiB cap (2048x2048 RGBA)
    inline constexpr uint32_t kMaxDdsDim      = 2048u;

    inline uint32_t ReadLe32(const uint8_t* p)
    {
        uint32_t v = 0;
        std::memcpy(&v, p, 4);
        return v;
    }

    // Bounds-checked raw LZ4 block decompressor (no frame header).
    // Returns true only when `src[0..srcLen)` decodes cleanly to exactly `dstLen` bytes.
    inline bool DecompressLz4Block(const uint8_t* src, size_t srcLen, uint8_t* dst, size_t dstLen)
    {
        if (!src || !dst || srcLen == 0 || dstLen == 0)
            return false;

        size_t si = 0;
        size_t di = 0;

        while (si < srcLen)
        {
            const uint8_t token = src[si++];

            // 1. Literal length + copy
            size_t litLen = static_cast<size_t>(token >> 4);
            if (litLen == 15)
            {
                uint8_t b = 255;
                while (b == 255)
                {
                    if (si >= srcLen) return false;
                    b = src[si++];
                    if (litLen > dstLen) return false;
                    litLen += b;
                }
            }
            if (litLen > srcLen - si || litLen > dstLen - di)
                return false;
            if (litLen > 0)
            {
                std::memcpy(dst + di, src + si, litLen);
                si += litLen;
                di += litLen;
            }

            // Last sequence ends after literals
            if (si == srcLen)
                break;

            // 2. Match offset (u16 LE, non-zero, within already-emitted output)
            if (srcLen - si < 2)
                return false;
            const size_t offset = static_cast<size_t>(src[si]) |
                                  (static_cast<size_t>(src[si + 1]) << 8);
            si += 2;
            if (offset == 0 || offset > di)
                return false;

            // 3. Match length (minmatch = 4) + byte-wise copy (handles overlapping RLE)
            size_t matchLen = static_cast<size_t>(token & 0x0Fu) + 4u;
            if ((token & 0x0Fu) == 15u)
            {
                uint8_t b = 255;
                while (b == 255)
                {
                    if (si >= srcLen) return false;
                    b = src[si++];
                    if (matchLen > dstLen) return false;
                    matchLen += b;
                }
            }
            if (matchLen > dstLen - di)
                return false;

            const size_t matchStart = di - offset;
            for (size_t k = 0; k < matchLen; ++k)
                dst[di + k] = dst[matchStart + k];
            di += matchLen;
        }

        return di == dstLen && si == srcLen;
    }

    // Sanity-checks a 128-byte DDS header against expected uncompressed `origSize`.
    inline bool ValidateDdsHeader(const uint8_t* hdr, size_t hdrLen, uint32_t origSize)
    {
        if (!hdr || hdrLen < kDdsHeaderSize)
            return false;
        if (std::memcmp(hdr, "DDS ", 4) != 0)
            return false;
        const uint32_t dwSize = ReadLe32(hdr + 4);
        const uint32_t height = ReadLe32(hdr + 12);
        const uint32_t width  = ReadLe32(hdr + 16);
        const uint32_t pol    = ReadLe32(hdr + 20);
        const uint32_t fourCC = ReadLe32(hdr + 84);
        if (dwSize != 124u || width == 0 || height == 0 || width > kMaxDdsDim || height > kMaxDdsDim)
            return false;

        // For standard DXT1/DXT3/DXT5 headers, verify mip0 linear size fits inside origSize.
        uint32_t blockBytes = 0;
        if (fourCC == 0x31545844u)      blockBytes = 8u;  // DXT1
        else if (fourCC == 0x33545844u) blockBytes = 16u; // DXT3
        else if (fourCC == 0x35545844u) blockBytes = 16u; // DXT5

        if (blockBytes > 0)
        {
            const uint64_t bw = (static_cast<uint64_t>(width) + 3u) / 4u;
            const uint64_t bh = (static_cast<uint64_t>(height) + 3u) / 4u;
            const uint64_t mip0 = bw * bh * blockBytes;
            if (kDdsHeaderSize + mip0 > origSize)
                return false;
            if (pol != 0 && pol != mip0)
                return false;
        }
        return true;
    }

    // Assembles a valid uncompressed DDS buffer from a PAMT/PAZ entry payload.
    // - Uncompressed fast path (`compSize == origSize`, `compType` 0 or 1): validates header & copies.
    // - PAMT compType==1 partial-LZ4 path (`compSize < origSize`): preserves the uncompressed
    //   128-byte DDS header verbatim and LZ4-decompresses `[128, compSize)` into `origSize - 128`.
    // - Any other `compType` with `compSize != origSize` is rejected cleanly.
    inline bool AssemblePamtDdsPayload(uint8_t compType,
                                       uint32_t compSize,
                                       uint32_t origSize,
                                       const uint8_t* rawIn,
                                       size_t rawInLen,
                                       std::vector<uint8_t>& ddsOut)
    {
        ddsOut.clear();
        if (!rawIn || rawInLen != compSize)
            return false;
        if (origSize < kDdsHeaderSize || origSize > kMaxDdsOrigSize)
            return false;
        if (compSize < kDdsHeaderSize || compSize > origSize)
            return false;

        if (!ValidateDdsHeader(rawIn, compSize, origSize))
            return false;

        if (compSize == origSize)
        {
            if (compType != 0 && compType != 1)
                return false;
            ddsOut.assign(rawIn, rawIn + origSize);
            return true;
        }

        if (compType != 1 || origSize <= kDdsHeaderSize || compSize <= kDdsHeaderSize)
            return false;

        ddsOut.resize(origSize);
        std::memcpy(ddsOut.data(), rawIn, kDdsHeaderSize);
        if (!DecompressLz4Block(rawIn + kDdsHeaderSize,
                                static_cast<size_t>(compSize - kDdsHeaderSize),
                                ddsOut.data() + kDdsHeaderSize,
                                static_cast<size_t>(origSize - kDdsHeaderSize)))
        {
            ddsOut.clear();
            return false;
        }
        return true;
    }
}
