#pragma once
#include <Windows.h>
#include <cstddef>
#include <cstdint>

// Guarded access to the game's memory, pattern scanning over the main module,
// and the MSVC RTTI walk. Everything that touches game memory in the loot
// engine goes through here so a stale pointer costs a skipped object, never a
// crash. Locals in the SEH functions stay POD.
namespace ml::mem
{
    struct Module { uintptr_t base = 0; size_t size = 0; };
    const Module& Game();                       // main executable, resolved once
    bool InImage(uintptr_t p);
    inline uintptr_t Rva(uintptr_t p) { return p ? p - Game().base : 0; }

    // Plausible user-mode pointer: above the null page, below the canonical limit.
    inline bool Plausible(uintptr_t a) { return a >= 0x10000 && (a >> 47) == 0; }

    // Committed + readable, via VirtualQuery with a small region cache. Use it
    // to vet pointers pulled out of large arrays where garbage is common (an
    // exception storm is far costlier than a cached query); the SEH readers
    // below are the second line of defence.
    bool Readable(uintptr_t p, size_t n);
    long FaultCount();

    bool Read8 (uintptr_t a, uint8_t*  out);
    bool Read16(uintptr_t a, uint16_t* out);
    bool Read32(uintptr_t a, uint32_t* out);
    bool Read64(uintptr_t a, uint64_t* out);
    bool ReadPtr(uintptr_t a, uintptr_t* out);  // also requires the value to be plausible
    bool ReadF32x3(uintptr_t a, float* out);
    bool ReadBytes(uintptr_t a, void* out, size_t n);
    // Printable ASCII C string, at most n-1 chars; false when not a string.
    bool ReadCString(uintptr_t a, char* out, size_t n);
    // Engine string: slot -> string object -> first qword = char*.
    bool ReadEngineString(uintptr_t slot, char* out, size_t n);

    // Strict 3-byte UTF-8 Unicode Roman numeral check (U+2160..U+217F: E2 85 A0..BF,
    // used by 5 Goblin_Merchant_Fabric_*_Ⅲ/Ⅳ/Ⅵ iteminfo string keys).
    inline bool IsUtf8RomanNumeral3(uint8_t b0, uint8_t b1, uint8_t b2)
    {
        return b0 == 0xE2 && b1 == 0x85 && b2 >= 0xA0 && b2 <= 0xBF;
    }

    // Pure validator for known-offset static table keys: printable ASCII plus
    // strict 3-byte UTF-8 Roman numerals only. Rejects arbitrary/truncated >= 0x80 bytes.
    inline bool ValidateTableKeyCString(const char* src, char* out, size_t n)
    {
        if (!src || !out || n == 0) return false;
        size_t i = 0;
        while (i < n - 1)
        {
            const uint8_t b0 = static_cast<uint8_t>(src[i]);
            if (b0 == 0) break;
            if (b0 >= 0x20 && b0 <= 0x7E)
            {
                out[i++] = static_cast<char>(b0);
                continue;
            }
            if (b0 == 0xE2)
            {
                if (i + 3 > n - 1) return false;
                const uint8_t b1 = static_cast<uint8_t>(src[i + 1]);
                const uint8_t b2 = static_cast<uint8_t>(src[i + 2]);
                if (!IsUtf8RomanNumeral3(b0, b1, b2)) return false;
                out[i]     = static_cast<char>(b0);
                out[i + 1] = static_cast<char>(b1);
                out[i + 2] = static_cast<char>(b2);
                i += 3;
                continue;
            }
            return false;
        }
        if (src[i] != 0) return false;
        out[i] = 0;
        return i > 0;
    }

    // Known-offset static table key readers (printable ASCII + strict UTF-8 Roman numerals).
    // Heuristic pointer-probing callers must continue using strict-ASCII ReadCString / ReadEngineString.
    bool ReadTableKeyCString(uintptr_t a, char* out, size_t n);
    bool ReadTableKeyString(uintptr_t slot, char* out, size_t n);
    // Pointer chain helper: *(p + off), plausible and readable.
    uintptr_t Deref(uintptr_t p, unsigned off);

    // IDA-style pattern ("48 8B ?? 05"). Scans the module's committed readable
    // spans. Find returns the first hit or 0; Count stops at maxCount.
    uintptr_t Find(const char* pattern);
    size_t    Count(const char* pattern, size_t maxCount = 8);
    // First hit for which visit() returns true, or 0.
    uintptr_t FindIf(const char* pattern, bool (*visit)(uintptr_t hit, void* ctx), void* ctx);
    // Unique hit or 0 (logs nothing; callers log).
    uintptr_t FindUnique(const char* pattern, size_t* hitsOut = nullptr);
    // Does the pattern match at exactly this address (guarded read)?
    bool MatchAt(uintptr_t addr, const char* pattern);
    // Resolve a rip-relative operand at the end of an instrLen-byte instruction.
    uintptr_t RipAt(uintptr_t instr, unsigned instrLen);

    // MSVC x64 RTTI: object -> vtable -> COL -> TypeDescriptor name (".?AV...").
    // Returns a pointer into the image or nullptr. RttiShort strips ".?AV".
    const char* RttiName(uintptr_t obj);
    const char* RttiShort(uintptr_t obj);
    // All vtables whose COL names exactly `decoratedName`; returns the count.
    int FindVtablesByName(const char* decoratedName, uintptr_t* out, int max);
    // Scan writable, non-executable sections for a qword pointing at an object
    // whose first qword is one of the vtables. Returns the global's address or 0.
    uintptr_t FindGlobalHoldingVtable(const uintptr_t* vtables, int n, long* candidates = nullptr);
    // Every global holding one of these vtables, not just the first.
    int FindGlobalsHoldingVtable(const uintptr_t* vtables, int n, uintptr_t* out, int maxOut);
    // True when `p` falls inside a writable, non-executable PE section.
    bool IsWritableData(uintptr_t p);
    // Exact null-terminated ASCII string in a non-executable PE section.
    uintptr_t FindStringInImage(const char* exactStr);
    // Vtables in non-executable PE sections whose `slotIndex` entry equals `fnAddr`.
    int FindVtablesBySlot(unsigned slotIndex, uintptr_t fnAddr, uintptr_t* out, int maxOut);
}
