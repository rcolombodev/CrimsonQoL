#include "mem.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace ml::mem
{
    // ------------------------------------------------------------ module ----
    const Module& Game()
    {
        static const Module m = []
        {
            Module r;
            const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
            if (!base) return r;
            const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
            if (dos->e_magic != IMAGE_DOS_SIGNATURE) return r;
            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
            if (nt->Signature != IMAGE_NT_SIGNATURE) return r;
            r.base = base;
            r.size = nt->OptionalHeader.SizeOfImage;
            return r;
        }();
        return m;
    }

    bool InImage(uintptr_t p)
    {
        const Module& m = Game();
        return m.base && p >= m.base && p < m.base + m.size;
    }

    // ---------------------------------------------------------- readable ----
    // VirtualQuery costs ~250 us in this process (the syscall is intercepted by
    // something), so results are cached per region for a few seconds. Entities
    // live in a few dozen heap regions, so the cache hit rate is high.
    namespace
    {
        struct Region { uintptr_t base, end; DWORD when; bool ok; };
        Region g_regs[256];
        int    g_regN = 0, g_regNext = 0;
        // Statically initialised, so there is no first-use window. The lazy
        // critical section it replaces let a second thread flip the ready
        // flag and enter the lock while the first was still initialising it.
        // Never taken twice on one thread, so it needs no recursion.
        SRWLOCK g_regLock = SRWLOCK_INIT;
        volatile LONG g_faults = 0;

        void RegLock()   { AcquireSRWLockExclusive(&g_regLock); }
        void RegUnlock() { ReleaseSRWLockExclusive(&g_regLock); }
    }

    long FaultCount() { return g_faults; }

    bool Readable(uintptr_t a, size_t n)
    {
        if (!Plausible(a) || n == 0) return false;
        const DWORD now = GetTickCount();
        // Which slot to refresh when the answer turns out to be stale.
        //
        // A stale hit used to fall through to VirtualQuery and then append a
        // second entry for the same region, leaving the stale one in place and
        // earlier in the array. The scan returns the first match, so from then
        // on it found the stale copy every time, broke out, and queried again.
        // The cache stopped working permanently for exactly the hot regions it
        // exists to cover, five seconds into a session, and filled with
        // duplicates while doing it.
        int reuse = -1;
        RegLock();
        for (int i = 0; i < g_regN; ++i)
        {
            if (a < g_regs[i].base || a + n > g_regs[i].end) continue;
            if (now - g_regs[i].when < 5000) { const bool ok = g_regs[i].ok; RegUnlock(); return ok; }
            reuse = i;
            break;
        }
        RegUnlock();
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery(reinterpret_cast<LPCVOID>(a), &mbi, sizeof mbi)) return false;
        const bool ok = mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD));
        const uintptr_t base = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
        const uintptr_t end  = base + mbi.RegionSize;
        RegLock();
        int slot;
        // The lock was dropped for the VirtualQuery, so another thread may have
        // moved this slot on. Overwriting it is still correct: it is a cache,
        // and the worst case is evicting somebody else's fresh entry.
        if (reuse >= 0 && reuse < g_regN) slot = reuse;
        else if (g_regN < 256) slot = g_regN++;
        else { slot = g_regNext; g_regNext = (g_regNext + 1) % 256; }
        g_regs[slot] = { base, end, now, ok };
        RegUnlock();
        return ok && (end - a) >= n;
    }

    // ----------------------------------------------------------- readers ----
    bool Read8(uintptr_t a, uint8_t* out)
    {
        if (!Plausible(a)) return false;
        __try { *out = *reinterpret_cast<volatile uint8_t*>(a); return true; }
        __except (EXCEPTION_EXECUTE_HANDLER) { InterlockedIncrement(&g_faults); return false; }
    }
    bool Read16(uintptr_t a, uint16_t* out)
    {
        if (!Plausible(a)) return false;
        __try { *out = *reinterpret_cast<volatile uint16_t*>(a); return true; }
        __except (EXCEPTION_EXECUTE_HANDLER) { InterlockedIncrement(&g_faults); return false; }
    }
    bool Read32(uintptr_t a, uint32_t* out)
    {
        if (!Plausible(a)) return false;
        __try { *out = *reinterpret_cast<volatile uint32_t*>(a); return true; }
        __except (EXCEPTION_EXECUTE_HANDLER) { InterlockedIncrement(&g_faults); return false; }
    }
    bool Read64(uintptr_t a, uint64_t* out)
    {
        if (!Plausible(a)) return false;
        __try { *out = *reinterpret_cast<volatile uint64_t*>(a); return true; }
        __except (EXCEPTION_EXECUTE_HANDLER) { InterlockedIncrement(&g_faults); return false; }
    }
    bool ReadPtr(uintptr_t a, uintptr_t* out)
    {
        uint64_t v = 0;
        if (!Read64(a, &v) || !Plausible(static_cast<uintptr_t>(v))) return false;
        *out = static_cast<uintptr_t>(v);
        return true;
    }
    bool ReadF32x3(uintptr_t a, float* out)
    {
        if (!Plausible(a)) return false;
        __try
        {
            out[0] = *reinterpret_cast<volatile float*>(a);
            out[1] = *reinterpret_cast<volatile float*>(a + 4);
            out[2] = *reinterpret_cast<volatile float*>(a + 8);
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { InterlockedIncrement(&g_faults); return false; }
    }
    bool ReadBytes(uintptr_t a, void* out, size_t n)
    {
        if (!Plausible(a)) return false;
        __try { memcpy(out, reinterpret_cast<const void*>(a), n); return true; }
        __except (EXCEPTION_EXECUTE_HANDLER) { InterlockedIncrement(&g_faults); return false; }
    }
    bool ReadCString(uintptr_t a, char* out, size_t n)
    {
        if (!Plausible(a) || n == 0) return false;
        __try
        {
            size_t i = 0;
            for (; i < n - 1; ++i)
            {
                const char c = *reinterpret_cast<volatile char*>(a + i);
                if (c == 0) break;
                if (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) > 0x7E) return false;
                out[i] = c;
            }
            out[i] = 0;
            return i > 0;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { InterlockedIncrement(&g_faults); return false; }
    }
    bool ReadEngineString(uintptr_t slot, char* out, size_t n)
    {
        uintptr_t obj = 0, cstr = 0;
        if (!ReadPtr(slot, &obj) || !ReadPtr(obj, &cstr)) return false;
        return ReadCString(cstr, out, n);
    }
    bool ReadTableKeyCString(uintptr_t a, char* out, size_t n)
    {
        if (!Plausible(a) || !out || n == 0) return false;
        __try
        {
            size_t i = 0;
            while (i < n - 1)
            {
                const uint8_t b0 = *reinterpret_cast<volatile uint8_t*>(a + i);
                if (b0 == 0) break;
                if (b0 >= 0x20 && b0 <= 0x7E)
                {
                    out[i++] = static_cast<char>(b0);
                    continue;
                }
                if (b0 == 0xE2)
                {
                    if (i + 3 > n - 1) return false;
                    const uint8_t b1 = *reinterpret_cast<volatile uint8_t*>(a + i + 1);
                    const uint8_t b2 = *reinterpret_cast<volatile uint8_t*>(a + i + 2);
                    if (!IsUtf8RomanNumeral3(b0, b1, b2)) return false;
                    out[i]     = static_cast<char>(b0);
                    out[i + 1] = static_cast<char>(b1);
                    out[i + 2] = static_cast<char>(b2);
                    i += 3;
                    continue;
                }
                return false;
            }
            if (*reinterpret_cast<volatile uint8_t*>(a + i) != 0) return false;
            out[i] = 0;
            return i > 0;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { InterlockedIncrement(&g_faults); return false; }
    }
    bool ReadTableKeyString(uintptr_t slot, char* out, size_t n)
    {
        uintptr_t obj = 0, cstr = 0;
        if (!ReadPtr(slot, &obj) || !ReadPtr(obj, &cstr)) return false;
        return ReadTableKeyCString(cstr, out, n);
    }
    uintptr_t Deref(uintptr_t p, unsigned off)
    {
        uintptr_t v = 0;
        if (!p || !ReadPtr(p + off, &v)) return 0;
        return Readable(v, 8) ? v : 0;
    }

    // ----------------------------------------------------------- scanner ----
    namespace
    {
        struct Pattern { std::vector<uint8_t> bytes; std::vector<bool> mask; size_t firstFixed = 0; };

        int Nibble(char c)
        {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        }

        Pattern Parse(const char* p)
        {
            Pattern out;
            for (size_t i = 0; p[i];)
            {
                const char c = p[i];
                if (c == ' ' || c == '\t') { ++i; continue; }
                if (c == '?')
                {
                    out.bytes.push_back(0); out.mask.push_back(false);
                    ++i; if (p[i] == '?') ++i;
                    continue;
                }
                const int hi = Nibble(c);
                if (hi < 0) { ++i; continue; }
                int lo = hi;
                if (Nibble(p[i + 1]) >= 0) { lo = Nibble(p[i + 1]); i += 2; } else ++i;
                out.bytes.push_back(static_cast<uint8_t>((hi << 4) | lo)); out.mask.push_back(true);
            }
            while (out.firstFixed < out.bytes.size() && !out.mask[out.firstFixed]) ++out.firstFixed;
            return out;
        }

        bool ReadableProtect(DWORD protect)
        {
            if (protect & PAGE_GUARD) return false;
            if (protect == PAGE_NOACCESS || protect == PAGE_EXECUTE) return false;
            return (protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
                               PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;
        }

        // Committed, readable, merged spans across the entire module (covering all
        // IMAGE_SCN_MEM_EXECUTE sections including .text, .shared, and .sxdata).
        // Walking real pages via VirtualQuery avoids trusting packed section flags.
        std::vector<std::pair<uintptr_t, uintptr_t>> Spans()
        {
            std::vector<std::pair<uintptr_t, uintptr_t>> out;
            const Module& m = Game();
            if (!m.base) return out;
            const uintptr_t end = m.base + m.size;
            uintptr_t a = m.base;
            MEMORY_BASIC_INFORMATION mbi{};
            while (a < end && VirtualQuery(reinterpret_cast<LPCVOID>(a), &mbi, sizeof mbi) == sizeof mbi)
            {
                const uintptr_t rb = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
                uintptr_t re = rb + mbi.RegionSize;
                if (re > end) re = end;
                if (mbi.State == MEM_COMMIT && ReadableProtect(mbi.Protect))
                {
                    if (!out.empty() && out.back().second == rb) out.back().second = re;
                    else out.emplace_back(rb, re);
                }
                if (mbi.RegionSize == 0) break;
                a = rb + mbi.RegionSize;
            }
            return out;
        }

        // Visits every hit in address order until visit() returns true.
        uintptr_t ScanAll(const Pattern& pat, bool (*visit)(uintptr_t, void*), void* ctx)
        {
            const size_t len = pat.bytes.size();
            if (!len || pat.firstFixed >= len) return 0;
            const uint8_t anchor = pat.bytes[pat.firstFixed];
            for (const auto& sp : Spans())
            {
                if (sp.second - sp.first < len) continue;
                const uint8_t* p    = reinterpret_cast<const uint8_t*>(sp.first);
                const uint8_t* last = reinterpret_cast<const uint8_t*>(sp.second - len);
                for (; p <= last; ++p)
                {
                    if (p[pat.firstFixed] != anchor) continue;
                    bool hit = true;
                    for (size_t i = 0; i < len; ++i)
                        if (pat.mask[i] && p[i] != pat.bytes[i]) { hit = false; break; }
                    if (hit && visit(reinterpret_cast<uintptr_t>(p), ctx)) return reinterpret_cast<uintptr_t>(p);
                }
            }
            return 0;
        }

        struct CountCtx { size_t n, max; uintptr_t first; };
        bool CountVisit(uintptr_t hit, void* c)
        {
            auto* cc = static_cast<CountCtx*>(c);
            if (!cc->n) cc->first = hit;
            return ++cc->n >= cc->max;
        }
    }

    uintptr_t Find(const char* pattern)
    {
        const Pattern pat = Parse(pattern);
        CountCtx cc{ 0, 1, 0 };
        ScanAll(pat, CountVisit, &cc);
        return cc.first;
    }
    size_t Count(const char* pattern, size_t maxCount)
    {
        const Pattern pat = Parse(pattern);
        CountCtx cc{ 0, maxCount, 0 };
        ScanAll(pat, CountVisit, &cc);
        return cc.n;
    }
    uintptr_t FindIf(const char* pattern, bool (*visit)(uintptr_t, void*), void* ctx)
    {
        const Pattern pat = Parse(pattern);
        return ScanAll(pat, visit, ctx);
    }
    uintptr_t FindUnique(const char* pattern, size_t* hitsOut)
    {
        const Pattern pat = Parse(pattern);
        CountCtx cc{ 0, 2, 0 };
        ScanAll(pat, CountVisit, &cc);
        if (hitsOut) *hitsOut = cc.n;
        return cc.n == 1 ? cc.first : 0;
    }
    bool MatchAt(uintptr_t addr, const char* pattern)
    {
        const Pattern pat = Parse(pattern);
        const size_t len = pat.bytes.size();
        if (!len) return false;
        uint8_t buf[128];
        if (len > sizeof buf || !ReadBytes(addr, buf, len)) return false;
        for (size_t i = 0; i < len; ++i)
            if (pat.mask[i] && buf[i] != pat.bytes[i]) return false;
        return true;
    }

    uintptr_t RipAt(uintptr_t instr, unsigned instrLen)
    {
        uint32_t d = 0;
        if (!Read32(instr + instrLen - 4, &d)) return 0;
        return instr + instrLen + static_cast<int32_t>(d);
    }

    // -------------------------------------------------------------- RTTI ----
    const char* RttiName(uintptr_t obj)
    {
        uintptr_t vt = 0, col = 0;
        if (!ReadPtr(obj, &vt) || !InImage(vt)) return nullptr;
        if (!ReadPtr(vt - 8, &col) || !InImage(col)) return nullptr;
        uint32_t sig = 0, tdOff = 0;
        if (!Read32(col, &sig) || sig != 1) return nullptr;
        if (!Read32(col + 0x0C, &tdOff) || !tdOff) return nullptr;
        const uintptr_t td = Game().base + tdOff;
        if (!InImage(td + 0x10)) return nullptr;
        uint8_t c = 0;
        if (!Read8(td + 0x10, &c) || c != '.') return nullptr;
        return reinterpret_cast<const char*>(td + 0x10);
    }
    const char* RttiShort(uintptr_t obj)
    {
        const char* n = RttiName(obj);
        if (n && n[0] == '.' && n[1] == '?' && n[2] == 'A') return n + 4;
        return n;
    }

    static bool MatchBytesSafe(const uint8_t* p, const char* name, size_t nlen)
    {
        __try { return *p == '.' && memcmp(p, name, nlen) == 0; }
        __except (EXCEPTION_EXECUTE_HANDLER) { InterlockedIncrement(&g_faults); return false; }
    }

    static bool ReadColPairSafe(uintptr_t p, uint32_t* outSig, uint32_t* outTdRva)
    {
        __try
        {
            const uint32_t* q = reinterpret_cast<const uint32_t*>(p);
            *outSig = q[0];
            *outTdRva = q[3];
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { InterlockedIncrement(&g_faults); return false; }
    }

    int FindVtablesByName(const char* name, uintptr_t* out, int max)
    {
        const Module& m = Game();
        if (!m.base || !name || !out || max <= 0) return 0;
        const size_t nlen = strlen(name) + 1;
        // TypeDescriptor: the decorated name lives at td+0x10. Packed builds
        // can expose more than one copy of the decorated name (for example in
        // trace/debug data), so retain every candidate and let the COL's RVA
        // reference identify the real descriptor instead of trusting the
        // first matching text occurrence.
        std::vector<uint32_t> tdRvas;
        for (const auto& sp : Spans())
        {
            if (sp.second - sp.first < nlen) continue;
            const uint8_t* p = reinterpret_cast<const uint8_t*>(sp.first);
            const uint8_t* last = reinterpret_cast<const uint8_t*>(sp.second - nlen);
            for (; p <= last; ++p)
            {
                if (!MatchBytesSafe(p, name, nlen)) continue;
                const uintptr_t td = reinterpret_cast<uintptr_t>(p) - 0x10;
                if (td < m.base || td - m.base > UINT32_MAX) continue;
                const uint32_t rva = static_cast<uint32_t>(td - m.base);
                if (std::find(tdRvas.begin(), tdRvas.end(), rva) == tdRvas.end()) tdRvas.push_back(rva);
            }
        }
        if (tdRvas.empty()) return 0;
        // COL: +0x00 signature 1, +0x0C TypeDescriptor RVA. The vtable follows
        // the qword that points at the COL.
        std::vector<uintptr_t> cols;
        for (const auto& sp : Spans())
        {
            for (uintptr_t p = sp.first & ~3ull; p + 0x18 <= sp.second; p += 4)
            {
                uint32_t sig = 0, tdRva = 0;
                if (!ReadColPairSafe(p, &sig, &tdRva) || sig != 1) continue;
                if (std::find(tdRvas.begin(), tdRvas.end(), tdRva) == tdRvas.end()) continue;
                if (std::find(cols.begin(), cols.end(), p) == cols.end()) cols.push_back(p);
            }
        }
        int n = 0;
        for (uintptr_t col : cols)
        {
            for (const auto& sp : Spans())
            {
                for (uintptr_t p = sp.first & ~7ull; p + 16 <= sp.second && n < max; p += 8)
                {
                    uint64_t val = 0;
                    if (!Read64(p, &val)) continue;
                    if (val == col)
                    {
                        const uintptr_t table = p + 8;
                        if (std::find(out, out + n, table) == out + n) out[n++] = table;
                        break;
                    }
                }
                if (n >= max) break;
            }
        }
        return n;
    }

    // outAll collects every global holding one of these vtables instead of
    // stopping at the first. There is more than one ClientActorManager in
    // memory and the first found is not necessarily the live one.
    static uintptr_t FindGlobalsImpl(const uintptr_t* vtables, int n, long* candidates,
                                     uintptr_t* outAll, int* outN, int maxOut)
    {
        const Module& m = Game();
        if (!m.base || n <= 0) return 0;
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(m.base);
        const auto* nt  = reinterpret_cast<const IMAGE_NT_HEADERS64*>(m.base + dos->e_lfanew);
        const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
        long cand = 0;
        for (int si = 0; si < nt->FileHeader.NumberOfSections; ++si)
        {
            const DWORD ch = sec[si].Characteristics;
            // Writable, non-executable data only: the game's globals live in
            // .srdata; .debug$P is huge and flagged both writable and executable.
            if (!(ch & IMAGE_SCN_MEM_WRITE) || (ch & IMAGE_SCN_MEM_EXECUTE)) continue;
            uintptr_t b = m.base + sec[si].VirtualAddress;
            uintptr_t e = b + sec[si].Misc.VirtualSize;
            if (e > m.base + m.size) e = m.base + m.size;
            for (uintptr_t rp = b; rp < e;)
            {
                MEMORY_BASIC_INFORMATION mbi;
                if (!VirtualQuery(reinterpret_cast<LPCVOID>(rp), &mbi, sizeof mbi)) break;
                uintptr_t rEnd = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
                if (rEnd > e) rEnd = e;
                if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) { rp = rEnd; continue; }
                for (uintptr_t p = rp & ~7ull; p + 8 <= rEnd; p += 8)
                {
                    uint64_t v = 0;
                    if (!Read64(p, &v)) continue;
                    if (!Plausible(static_cast<uintptr_t>(v)) || InImage(static_cast<uintptr_t>(v))) continue;
                    ++cand;
                    uint64_t head = 0;
                    if (!Read64(static_cast<uintptr_t>(v), &head)) continue;
                    for (int i = 0; i < n; ++i)
                        if (head == vtables[i])
                        {
                            if (outAll && *outN < maxOut) outAll[(*outN)++] = p;
                            if (!outAll) { if (candidates) *candidates = cand; return p; }
                        }
                }
                rp = rEnd;
            }
        }
        if (candidates) *candidates = cand;
        return 0;
    }

    uintptr_t FindGlobalHoldingVtable(const uintptr_t* vtables, int n, long* candidates)
    {
        return FindGlobalsImpl(vtables, n, candidates, nullptr, nullptr, 0);
    }

    int FindGlobalsHoldingVtable(const uintptr_t* vtables, int n, uintptr_t* out, int maxOut)
    {
        int found = 0;
        FindGlobalsImpl(vtables, n, nullptr, out, &found, maxOut);
        return found;
    }

    bool IsWritableData(uintptr_t p)
    {
        const Module& m = Game();
        if (!m.base || p < m.base || p >= m.base + m.size) return false;
        const uintptr_t rva = p - m.base;
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(m.base);
        const auto* nt  = reinterpret_cast<const IMAGE_NT_HEADERS64*>(m.base + dos->e_lfanew);
        const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
        for (int si = 0; si < nt->FileHeader.NumberOfSections; ++si)
        {
            const DWORD va = sec[si].VirtualAddress;
            const DWORD vs = sec[si].Misc.VirtualSize;
            if (rva < va || rva >= static_cast<uintptr_t>(va) + vs) continue;
            const DWORD ch = sec[si].Characteristics;
            return (ch & IMAGE_SCN_MEM_WRITE) != 0 && (ch & IMAGE_SCN_MEM_EXECUTE) == 0;
        }
        return false;
    }

    uintptr_t FindStringInImage(const char* exactStr)
    {
        if (!exactStr || !exactStr[0]) return 0;
        const Module& m = Game();
        if (!m.base) return 0;
        const size_t len = strlen(exactStr);
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(m.base);
        const auto* nt  = reinterpret_cast<const IMAGE_NT_HEADERS64*>(m.base + dos->e_lfanew);
        const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
        for (int si = 0; si < nt->FileHeader.NumberOfSections; ++si)
        {
            if (sec[si].Characteristics & IMAGE_SCN_MEM_EXECUTE) continue;
            uintptr_t b = m.base + sec[si].VirtualAddress;
            uintptr_t e = b + sec[si].SizeOfRawData;
            if (e > m.base + m.size) e = m.base + m.size;
            for (uintptr_t rp = b; rp < e;)
            {
                MEMORY_BASIC_INFORMATION mbi{};
                if (!VirtualQuery(reinterpret_cast<LPCVOID>(rp), &mbi, sizeof mbi)) break;
                uintptr_t rEnd = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
                if (rEnd > e) rEnd = e;
                if (mbi.State == MEM_COMMIT && ReadableProtect(mbi.Protect) && rEnd > rp + len)
                {
                    const uint8_t* ptr = reinterpret_cast<const uint8_t*>(rp);
                    const size_t avail = static_cast<size_t>(rEnd - rp);
                    for (size_t i = 0; i + len < avail; ++i)
                    {
                        if (ptr[i] != static_cast<uint8_t>(exactStr[0])) continue;
                        if (ptr[i + len] != 0) continue;
                        if (i > 0 && ptr[i - 1] >= 32 && ptr[i - 1] < 127) continue;
                        if (memcmp(ptr + i, exactStr, len) == 0)
                            return rp + i;
                    }
                }
                if (!mbi.RegionSize) break;
                rp = rEnd;
            }
        }
        return 0;
    }

    int FindVtablesBySlot(unsigned slotIndex, uintptr_t fnAddr, uintptr_t* out, int maxOut)
    {
        if (!fnAddr || !out || maxOut <= 0) return 0;
        const Module& m = Game();
        if (!m.base) return 0;
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(m.base);
        const auto* nt  = reinterpret_cast<const IMAGE_NT_HEADERS64*>(m.base + dos->e_lfanew);
        const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
        const uintptr_t slotOff = static_cast<uintptr_t>(slotIndex) * sizeof(uintptr_t);
        int found = 0;
        for (int si = 0; si < nt->FileHeader.NumberOfSections && found < maxOut; ++si)
        {
            if (sec[si].Characteristics & IMAGE_SCN_MEM_EXECUTE) continue;
            uintptr_t b = m.base + sec[si].VirtualAddress;
            uintptr_t e = b + sec[si].SizeOfRawData;
            if (e > m.base + m.size) e = m.base + m.size;
            for (uintptr_t rp = b; rp < e && found < maxOut;)
            {
                MEMORY_BASIC_INFORMATION mbi{};
                if (!VirtualQuery(reinterpret_cast<LPCVOID>(rp), &mbi, sizeof mbi)) break;
                uintptr_t rEnd = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
                if (rEnd > e) rEnd = e;
                if (mbi.State == MEM_COMMIT && ReadableProtect(mbi.Protect))
                {
                    for (uintptr_t p = (rp + 7) & ~7ull; p + sizeof(uintptr_t) <= rEnd && found < maxOut; p += 8)
                    {
                        uint64_t q = 0;
                        if (!Read64(p, &q) || q != fnAddr) continue;
                        if (p < b + slotOff) continue;
                        const uintptr_t vt = p - slotOff;
                        uintptr_t slot0 = 0;
                        if (!InImage(vt) || !ReadPtr(vt, &slot0) || !InImage(slot0)) continue;
                        if (std::find(out, out + found, vt) == out + found)
                            out[found++] = vt;
                    }
                }
                if (!mbi.RegionSize) break;
                rp = rEnd;
            }
        }
        return found;
    }
}
