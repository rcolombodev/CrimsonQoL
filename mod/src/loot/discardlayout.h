#pragma once
#include <cstddef>
#include <cstdint>

// Where a hand drop's landing spot sits in the discard request, by the body
// length the request carries at +3. DROP.md has both layouts.
//
// 2.03.00 sent a 230-byte body: the inventory key, the slot and the amount,
// then the spot as three floats at +0x11. On 1.0.0.3840 the body is 234
// bytes. Key, slot and amount have not moved, but the transform behind them
// is a 222-byte block and the spot is its field at +0xC0, which is +0xD1 in
// the packet: the parser's reader (+0x279AD90) fills the block from +0x11 in
// order, and the drop routine's zero test (+0x279AC00) reads +0xC0 of it.
// At +0x11 that build carries something else, so reading it there handed the
// scan a spot that had nothing to do with the drop.
//
// 0 means the length is one nobody has read, and the scan then measures from
// where the player stood when it heard of the drop.
namespace ml::loot
{
    constexpr uint16_t kDiscardBody2030 = 230;
    constexpr uint16_t kDiscardBody3840 = 234;

    inline unsigned DiscardSpotOffset(uint16_t bodyLen)
    {
        if (bodyLen == kDiscardBody2030) return 0x11;
        if (bodyLen == kDiscardBody3840) return 0xD1;
        return 0;
    }

    // Where in the exe's TLS block the drop routine finds the server's context,
    // read out of the routine's own code. Issue #252. 2.03.00 through 3732 kept
    // it at +0x250. On 1.0.0.3840 the routine loads it at +0x260:
    //
    //   B9 60 02 00 00        mov ecx, 0x260
    //   48 8D 95 A0 00 00 00  lea rdx, [rbp+0xA0]
    //   48 8B 75 80           mov rsi, [rbp-0x80]   ; the TLS block
    //   48 8B 0C 31           mov rcx, [rcx+rsi]    ; the context
    //
    // and hands it to the next call. So the offset is a `mov ecx, imm32` of a
    // pointer-aligned value followed within 16 bytes by a load into rcx from
    // [rcx + another register]. The world-root byte at +0x1FB beside it is
    // read the same way but is not aligned and is compared, not loaded.
    // 0 when nothing in `code` reads that way.
    inline unsigned ContextOffsetIn(const uint8_t* code, size_t n)
    {
        for (size_t i = 0; i + 5 <= n; ++i)
        {
            if (code[i] != 0xB9) continue;
            const unsigned imm = code[i + 1] | (code[i + 2] << 8) | (code[i + 3] << 16) | (static_cast<unsigned>(code[i + 4]) << 24);
            if (imm < 0x100 || imm >= 0x1000 || (imm & 7)) continue;
            for (size_t j = i + 5; j < i + 21 && j + 4 <= n; ++j)
            {
                const uint8_t rex = code[j], sib = code[j + 3];
                if ((rex & 0xFC) != 0x48 || code[j + 1] != 0x8B || code[j + 2] != 0x0C) continue;
                const bool baseRcx = (sib & 7) == 1 && !(rex & 1);
                const bool indexRcx = ((sib >> 3) & 7) == 1 && !(rex & 2);
                if (baseRcx || indexRcx) return imm;
            }
        }
        // Fallback for v2.07.03+, where the drop routine loads the TLS context
        // through a helper instead of an inline `mov rcx, [rcx+rsi]`:
        //   65 48 8B 04 25 58 00 00 00  mov rax, gs:[0x58]
        //   ...
        //   BA 10 00 00 00              mov edx, 0x10
        //   B9 60 02 00 00              mov ecx, 0x260
        //   ... E8 rel32                call helper
        static const uint8_t kGsTls[] = { 0x65, 0x48, 0x8B, 0x04, 0x25, 0x58, 0x00, 0x00, 0x00 };
        for (size_t i = 0; i + sizeof kGsTls <= n; ++i)
        {
            if (code[i] != 0x65) continue;
            bool match = true;
            for (size_t k = 1; k < sizeof kGsTls; ++k)
                if (code[i + k] != kGsTls[k]) { match = false; break; }
            if (!match) continue;
            for (size_t j = i + sizeof kGsTls; j < i + sizeof kGsTls + 16 && j + 5 <= n; ++j)
            {
                if (code[j] != 0xB9) continue;
                const unsigned imm = code[j + 1] | (code[j + 2] << 8) | (code[j + 3] << 16) | (static_cast<unsigned>(code[j + 4]) << 24);
                if (imm < 0x100 || imm >= 0x1000 || (imm & 7)) continue;
                for (size_t c = j + 5; c < j + 20 && c + 5 <= n; ++c)
                    if (code[c] == 0xE8) return imm;
            }
        }
        return 0;
    }
}
