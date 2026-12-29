#include "compat_resolve.h"

#include <Windows.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include "../core/log.h"
#include "signatures.h"

namespace ml::compat
{
    namespace
    {
        struct PatternByte
        {
            uint8_t val  = 0;
            bool    wild = false;
        };

        std::vector<PatternByte> ParsePattern(const char* pat)
        {
            std::vector<PatternByte> out;
            if (!pat) return out;
            for (const char* p = pat; *p; )
            {
                while (*p == ' ' || *p == '\t') ++p;
                if (!*p) break;
                if (*p == '?')
                {
                    out.push_back({ 0, true });
                    while (*p && *p != ' ' && *p != '\t') ++p;
                }
                else
                {
                    char* end = nullptr;
                    const unsigned long v = strtoul(p, &end, 16);
                    if (end == p) break;
                    out.push_back({ static_cast<uint8_t>(v & 0xFFu), false });
                    p = end;
                }
            }
            return out;
        }

        std::string Trim(const char* s)
        {
            while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') ++s;
            size_t len = strlen(s);
            while (len && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' || s[len - 1] == '\n')) --len;
            return std::string(s, len);
        }

        uint32_t ReadU32Le(const uint8_t* p)
        {
            uint32_t v = 0;
            memcpy(&v, p, sizeof v);
            return v;
        }

        int32_t ReadI32Le(const uint8_t* p)
        {
            int32_t v = 0;
            memcpy(&v, p, sizeof v);
            return v;
        }

        uint64_t ReadU64Le(const uint8_t* p)
        {
            uint64_t v = 0;
            memcpy(&v, p, sizeof v);
            return v;
        }

        bool InWh2Range(int32_t disp)
        {
            return disp >= 0x100 && disp <= 0x2000;
        }

        struct FieldVote
        {
            unsigned value     = 0;
            bool     seen      = false;
            bool     ambiguous = false;

            void Record(int32_t disp)
            {
                if (!InWh2Range(disp))
                {
                    ambiguous = true;
                    return;
                }
                const unsigned u = static_cast<unsigned>(disp);
                if (!seen)
                {
                    value = u;
                    seen = true;
                }
                else if (value != u)
                {
                    ambiguous = true;
                }
            }

            bool Valid() const { return seen && !ambiguous; }
        };

        std::string FormatExeId(uint32_t tds, uint32_t soi, const char* shaShort)
        {
            char buf[96] = {};
            const char* sha = (shaShort && shaShort[0]) ? shaShort : "0000000000000000";
            snprintf(buf, sizeof buf, "%08X_%08X_%s", tds, soi, sha);
            return buf;
        }

        bool MatchAtRaw(const uint8_t* data, size_t avail, const std::vector<PatternByte>& pat)
        {
            if (pat.empty() || avail < pat.size()) return false;
            for (size_t i = 0; i < pat.size(); ++i)
            {
                if (!pat[i].wild && data[i] != pat[i].val) return false;
            }
            return true;
        }
    }

    bool ParsePeHeader(const uint8_t* data, size_t size, PeInfo* out)
    {
        if (!data || !out || size < sizeof(IMAGE_DOS_HEADER)) return false;
        *out = {};
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(data);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
        if (dos->e_lfanew < static_cast<LONG>(sizeof(IMAGE_DOS_HEADER))) return false;
        const size_t peOff = static_cast<size_t>(dos->e_lfanew);
        if (peOff + sizeof(IMAGE_NT_HEADERS64) > size) return false;

        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(data + peOff);
        if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
        if (nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return false;

        const size_t secOff = peOff + 4 + sizeof(IMAGE_FILE_HEADER) + nt->FileHeader.SizeOfOptionalHeader;
        const unsigned nSec = nt->FileHeader.NumberOfSections;
        if (nSec == 0 || nSec > 96) return false;
        if (secOff + static_cast<size_t>(nSec) * sizeof(IMAGE_SECTION_HEADER) > size) return false;

        out->timeDateStamp = nt->FileHeader.TimeDateStamp;
        out->sizeOfImage   = nt->OptionalHeader.SizeOfImage;
        out->imageBase     = nt->OptionalHeader.ImageBase;
        out->sections.reserve(nSec);
        const auto* secs = reinterpret_cast<const IMAGE_SECTION_HEADER*>(data + secOff);
        for (unsigned i = 0; i < nSec; ++i)
        {
            PeSection s{};
            memcpy(s.name, secs[i].Name, 8);
            s.name[8]         = '\0';
            s.virtualAddress  = secs[i].VirtualAddress;
            s.virtualSize     = secs[i].Misc.VirtualSize;
            s.rawPtr          = secs[i].PointerToRawData;
            s.rawSize         = secs[i].SizeOfRawData;
            s.characteristics = secs[i].Characteristics;
            out->sections.push_back(s);
        }
        return true;
    }

    bool ParsePeStampAndSize(const uint8_t* data, size_t size, uint32_t* outTds, uint32_t* outSoi)
    {
        if (!data || size < sizeof(IMAGE_DOS_HEADER)) return false;
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(data);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
        if (dos->e_lfanew < static_cast<LONG>(sizeof(IMAGE_DOS_HEADER))) return false;
        const size_t peOff = static_cast<size_t>(dos->e_lfanew);
        if (peOff + sizeof(IMAGE_NT_HEADERS64) > size) return false;
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(data + peOff);
        if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
        if (nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return false;
        if (outTds) *outTds = nt->FileHeader.TimeDateStamp;
        if (outSoi) *outSoi = nt->OptionalHeader.SizeOfImage;
        return true;
    }

    CacheStatus LoadAndValidateCacheFile(const wchar_t* path,
                                         uint32_t exeTds,
                                         uint32_t exeSoi,
                                         const char* exeShaShort,
                                         size_t maxRva,
                                         std::unordered_map<std::string, uintptr_t>* outRvas,
                                         std::string* outDetail)
    {
        if (outRvas) outRvas->clear();
        if (outDetail) outDetail->clear();
        if (!path || !path[0] || !outRvas) return CacheStatus::Invalid;

        FILE* f = _wfopen(path, L"rb");
        if (!f) return CacheStatus::Missing;

        std::string section;
        std::string fileId;
        std::string fileSha;
        uint32_t fileTds = 0;
        uint32_t fileSoi = 0;
        bool hasId = false, hasSha = false, hasTds = false, hasSoi = false;
        std::unordered_map<std::string, uintptr_t> parsed;

        char line[512] = {};
        while (fgets(line, sizeof line, f))
        {
            std::string t = Trim(line);
            if (t.empty() || t[0] == ';' || t[0] == '#') continue;
            if (t.front() == '[' && t.back() == ']')
            {
                section = t.substr(1, t.size() - 2);
                continue;
            }
            const size_t eq = t.find('=');
            if (eq == std::string::npos) continue;
            std::string k = Trim(t.substr(0, eq).c_str());
            std::string v = Trim(t.substr(eq + 1).c_str());
            if (section == "exe")
            {
                if (k == "id")
                {
                    fileId = v;
                    hasId = true;
                }
                else if (k == "sha256_short")
                {
                    fileSha = v;
                    hasSha = true;
                }
                else if (k == "time_date_stamp")
                {
                    char* end = nullptr;
                    const unsigned long long val = _strtoui64(v.c_str(), &end, 0);
                    if (end && *end == '\0')
                    {
                        fileTds = static_cast<uint32_t>(val);
                        hasTds = true;
                    }
                }
                else if (k == "size_of_image")
                {
                    char* end = nullptr;
                    const unsigned long long val = _strtoui64(v.c_str(), &end, 0);
                    if (end && *end == '\0')
                    {
                        fileSoi = static_cast<uint32_t>(val);
                        hasSoi = true;
                    }
                }
            }
            else if (section == "rvas" && !k.empty() && !v.empty())
            {
                char* end = nullptr;
                const unsigned long long rva = _strtoui64(v.c_str(), &end, 0);
                if (end && *end == '\0' && rva > 0 && (maxRva == 0 || rva < maxRva))
                    parsed[k] = static_cast<uintptr_t>(rva);
            }
        }
        fclose(f);

        const std::string expectedId = FormatExeId(exeTds, exeSoi, exeShaShort);
        const bool shaMatches = (!exeShaShort || !exeShaShort[0] || !hasSha || fileSha == exeShaShort);
        const bool idMatches  = (!hasId || fileId == expectedId);
        const bool tdsMatches = (hasTds && fileTds == exeTds);
        const bool soiMatches = (hasSoi && fileSoi == exeSoi);

        if (tdsMatches && soiMatches && shaMatches && idMatches)
        {
            *outRvas = std::move(parsed);
            return CacheStatus::Matched;
        }

        outRvas->clear();
        DeleteFileW(path);
        if (outDetail)
        {
            char buf[192] = {};
            snprintf(buf, sizeof buf,
                     "cached tds=0x%08X soi=0x%08X id='%s', exe tds=0x%08X soi=0x%08X id='%s'",
                     fileTds, fileSoi, hasId ? fileId.c_str() : "none",
                     exeTds, exeSoi, expectedId.c_str());
            *outDetail = buf;
        }
        return CacheStatus::ExeChanged;
    }

    bool WriteCacheFile(const wchar_t* path,
                        uint32_t exeTds,
                        uint32_t exeSoi,
                        const char* exeShaShort,
                        const std::unordered_map<std::string, uintptr_t>& rvas)
    {
        if (!path || !path[0]) return false;
        std::vector<std::pair<std::string, uintptr_t>> items(rvas.begin(), rvas.end());
        std::sort(items.begin(), items.end(), [](const auto& a, const auto& b) { return a.first < b.first; });

        const std::wstring tmpPath = std::wstring(path) + L".tmp";
        FILE* f = _wfopen(tmpPath.c_str(), L"wb");
        if (!f) return false;

        const std::string exeId = FormatExeId(exeTds, exeSoi, exeShaShort);
        const char* sha = (exeShaShort && exeShaShort[0]) ? exeShaShort : "0000000000000000";
        fprintf(f, "[exe]\n");
        fprintf(f, "id=%s\n", exeId.c_str());
        fprintf(f, "time_date_stamp=0x%08X\n", exeTds);
        fprintf(f, "size_of_image=0x%08X\n", exeSoi);
        fprintf(f, "sha256_short=%s\n", sha);
        fprintf(f, "\n[rvas]\n");
        for (const auto& [k, v] : items)
            fprintf(f, "%s=0x%llX\n", k.c_str(), static_cast<unsigned long long>(v));
        fclose(f);

        if (MoveFileExW(tmpPath.c_str(), path, MOVEFILE_REPLACE_EXISTING))
            return true;
        DeleteFileW(tmpPath.c_str());
        return false;
    }

    bool FindBaseOpenCalls(const uint8_t* openBuf, size_t openLen, uint64_t openRva,
                           std::vector<uint64_t>* outTargets)
    {
        if (!openBuf || !outTargets || openLen < 5) return false;
        outTargets->clear();
        const size_t limit = std::min<size_t>(openLen, 0x60);

        auto addUnique = [&](uint64_t tgt) {
            if (std::find(outTargets->begin(), outTargets->end(), tgt) == outTargets->end())
                outTargets->push_back(tgt);
        };

        // Pass 1: prioritize direct `mov rcx, rdi/rbx/rcx; call rel32` (this-call to baseOpen).
        for (size_t i = 0; i + 8 <= limit; ++i)
        {
            if (openBuf[i] == 0x48 && openBuf[i + 1] == 0x8B &&
                (openBuf[i + 2] == 0xCF || openBuf[i + 2] == 0xCB || openBuf[i + 2] == 0xD9) &&
                openBuf[i + 3] == 0xE8)
            {
                const int32_t rel = ReadI32Le(openBuf + i + 4);
                const int64_t tgt = static_cast<int64_t>(openRva + i + 8) + rel;
                if (tgt > 0) addUnique(static_cast<uint64_t>(tgt));
            }
        }
        // Pass 2: any remaining early E8 calls.
        for (size_t i = 0; i + 5 <= limit; ++i)
        {
            if (openBuf[i] == 0xE8)
            {
                const int32_t rel = ReadI32Le(openBuf + i + 1);
                const int64_t tgt = static_cast<int64_t>(openRva + i + 5) + rel;
                if (tgt > 0) addUnique(static_cast<uint64_t>(tgt));
            }
        }
        return !outTargets->empty();
    }

    bool ExtractWarehouse2Offsets(const uint8_t* updateBuf, size_t updateLen,
                                  const uint8_t* openBuf, size_t openLen,
                                  const uint8_t* baseOpenBuf, size_t baseOpenLen,
                                  Wh2Offsets* out)
    {
        if (!out) return false;
        *out = {};
        if (!updateBuf || !openBuf || !baseOpenBuf || updateLen < 12 || openLen < 12 || baseOpenLen < 16)
            return false;

        FieldVote invKey, reqInvKey, init3FE, active401, mode409, dstKey;

        // 1) update (slot 36): `cmp byte [reg+disp32], 0; je`
        for (size_t i = 0; i + 8 <= updateLen; ++i)
        {
            if (updateBuf[i] == 0x80 && updateBuf[i + 1] >= 0xB8 && updateBuf[i + 1] <= 0xBF &&
                updateBuf[i + 6] == 0x00 &&
                (updateBuf[i + 7] == 0x74 || (i + 8 < updateLen && updateBuf[i + 7] == 0x0F && updateBuf[i + 8] == 0x84)))
            {
                active401.Record(ReadI32Le(updateBuf + i + 2));
                break;
            }
        }

        // 2) open (slot 17):
        //    - init3FE: `cmp byte [reg+disp32], 0; je`
        //    - mode409: `cmp byte [reg+disp32], 4|5; jne`
        for (size_t i = 0; i + 8 <= openLen; ++i)
        {
            if (openBuf[i] == 0x80 && openBuf[i + 1] >= 0xB8 && openBuf[i + 1] <= 0xBF)
            {
                const int32_t disp = ReadI32Le(openBuf + i + 2);
                const uint8_t imm = openBuf[i + 6];
                const bool isJe  = (openBuf[i + 7] == 0x74 || (i + 8 < openLen && openBuf[i + 7] == 0x0F && openBuf[i + 8] == 0x84));
                const bool isJne = (openBuf[i + 7] == 0x75 || (i + 8 < openLen && openBuf[i + 7] == 0x0F && openBuf[i + 8] == 0x85));
                if (imm == 0x00 && isJe && !init3FE.seen)
                    init3FE.Record(disp);
                else if ((imm == 0x04 || imm == 0x05) && isJne)
                    mode409.Record(disp);
            }
        }

        // 3) baseOpen (callee of open): cross-check all 6 fields.
        for (size_t i = 0; i + 8 <= baseOpenLen; ++i)
        {
            // init3FE: `cmp byte [reg+disp32], 0; je`
            if (baseOpenBuf[i] == 0x80 && baseOpenBuf[i + 1] >= 0xB8 && baseOpenBuf[i + 1] <= 0xBF &&
                baseOpenBuf[i + 6] == 0x00 && baseOpenBuf[i + 7] == 0x74)
            {
                init3FE.Record(ReadI32Le(baseOpenBuf + i + 2));
            }
            // mode409: `cmp byte [reg+disp32], 4|5; jne`
            if (baseOpenBuf[i] == 0x80 && baseOpenBuf[i + 1] >= 0xB8 && baseOpenBuf[i + 1] <= 0xBF &&
                (baseOpenBuf[i + 6] == 0x04 || baseOpenBuf[i + 6] == 0x05) && baseOpenBuf[i + 7] == 0x75)
            {
                mode409.Record(ReadI32Le(baseOpenBuf + i + 2));
            }
            // active401: `40 38 B0..B7 <disp32> 0F 84`
            if (i + 9 <= baseOpenLen &&
                baseOpenBuf[i] == 0x40 && baseOpenBuf[i + 1] == 0x38 &&
                baseOpenBuf[i + 2] >= 0xB0 && baseOpenBuf[i + 2] <= 0xB7 &&
                baseOpenBuf[i + 7] == 0x0F && baseOpenBuf[i + 8] == 0x84)
            {
                active401.Record(ReadI32Le(baseOpenBuf + i + 3));
            }
            // invKey + dstContainerKey pair:
            // `66 89 80..87 <invKey:d32> 48 8B 41 28 48 89 80..87 <dstKey:d32>`
            if (i + 18 <= baseOpenLen &&
                baseOpenBuf[i] == 0x66 && baseOpenBuf[i + 1] == 0x89 &&
                baseOpenBuf[i + 2] >= 0x80 && baseOpenBuf[i + 2] <= 0x87 &&
                baseOpenBuf[i + 7] == 0x48 && baseOpenBuf[i + 8] == 0x8B &&
                baseOpenBuf[i + 9] == 0x41 && baseOpenBuf[i + 10] == 0x28 &&
                baseOpenBuf[i + 11] == 0x48 && baseOpenBuf[i + 12] == 0x89 &&
                baseOpenBuf[i + 13] >= 0x80 && baseOpenBuf[i + 13] <= 0x87)
            {
                invKey.Record(ReadI32Le(baseOpenBuf + i + 3));
                dstKey.Record(ReadI32Le(baseOpenBuf + i + 14));
            }
            // dstContainerKey cross-check: `48 8B 90..97 <dstKey:d32> 48 83 FA FF (74|0F 84)`
            if (i + 12 <= baseOpenLen &&
                baseOpenBuf[i] == 0x48 && baseOpenBuf[i + 1] == 0x8B &&
                baseOpenBuf[i + 2] >= 0x90 && baseOpenBuf[i + 2] <= 0x97 &&
                baseOpenBuf[i + 7] == 0x48 && baseOpenBuf[i + 8] == 0x83 &&
                baseOpenBuf[i + 9] == 0xFA && baseOpenBuf[i + 10] == 0xFF &&
                (baseOpenBuf[i + 11] == 0x74 || (i + 12 < baseOpenLen && baseOpenBuf[i + 11] == 0x0F && baseOpenBuf[i + 12] == 0x84)))
            {
                dstKey.Record(ReadI32Le(baseOpenBuf + i + 3));
            }
            // reqInvKey: `45 0F B7 40 30 0F B7 90..97 <reqInvKey:d32> 48 8B 89`
            if (i + 15 <= baseOpenLen &&
                baseOpenBuf[i] == 0x45 && baseOpenBuf[i + 1] == 0x0F && baseOpenBuf[i + 2] == 0xB7 &&
                baseOpenBuf[i + 3] == 0x40 && baseOpenBuf[i + 4] == 0x30 &&
                baseOpenBuf[i + 5] == 0x0F && baseOpenBuf[i + 6] == 0xB7 &&
                baseOpenBuf[i + 7] >= 0x90 && baseOpenBuf[i + 7] <= 0x97 &&
                baseOpenBuf[i + 12] == 0x48 && baseOpenBuf[i + 13] == 0x8B && baseOpenBuf[i + 14] == 0x89)
            {
                reqInvKey.Record(ReadI32Le(baseOpenBuf + i + 8));
            }
            // reqInvKey alternate: `0F B7 90..97 <reqInvKey:d32> 48 8B 89 10 01 00 00`
            else if (i + 14 <= baseOpenLen &&
                     baseOpenBuf[i] == 0x0F && baseOpenBuf[i + 1] == 0xB7 &&
                     baseOpenBuf[i + 2] >= 0x90 && baseOpenBuf[i + 2] <= 0x97 &&
                     baseOpenBuf[i + 7] == 0x48 && baseOpenBuf[i + 8] == 0x8B &&
                     baseOpenBuf[i + 9] == 0x89 && baseOpenBuf[i + 10] == 0x10 &&
                     baseOpenBuf[i + 11] == 0x01 && baseOpenBuf[i + 12] == 0x00 && baseOpenBuf[i + 13] == 0x00)
            {
                reqInvKey.Record(ReadI32Le(baseOpenBuf + i + 3));
            }
        }

        if (!invKey.Valid() || !reqInvKey.Valid() || !init3FE.Valid() ||
            !active401.Valid() || !mode409.Valid() || !dstKey.Valid())
            return false;

        if ((invKey.value % 2) != 0) return false;
        if (reqInvKey.value != invKey.value + 2) return false;
        if ((dstKey.value % 8) != 0) return false;
        if (!(invKey.value < reqInvKey.value &&
              reqInvKey.value < init3FE.value &&
              init3FE.value < active401.value &&
              active401.value < mode409.value &&
              mode409.value < dstKey.value))
            return false;
        if (dstKey.value - invKey.value > 0x40) return false;

        out->invKey          = invKey.value;
        out->reqInvKey       = reqInvKey.value;
        out->init3FE         = init3FE.value;
        out->active401       = active401.value;
        out->mode409         = mode409.value;
        out->dstContainerKey = dstKey.value;
        out->valid           = true;
        return true;
    }

    static bool ValidBucketStride(unsigned s)
    {
        return s >= 0x10 && s <= 0x200 && (s % 8 == 0);
    }

    bool DecodeStrideInstruction(const uint8_t* p, size_t avail, unsigned* outStride, size_t* outLen)
    {
        if (!p || !outStride) return false;
        *outStride = 0;
        if (outLen) *outLen = 0;

        // Form 1: lea r64, [idx + idx * scale] ; shl r64, imm8
        // Example: 4C 8D 24 40 49 C1 E4 04 -> (1 + 2) << 4 = 0x30
        if (avail >= 8 &&
            (p[0] & 0xF8) == 0x48 && p[1] == 0x8D && (p[2] & 0xC7) == 0x04)
        {
            const uint8_t sib = p[3];
            const unsigned scaleShift = (sib >> 6) & 3u;
            const unsigned idx  = (sib >> 3) & 7u;
            const unsigned base = sib & 7u;
            const bool rexB = (p[0] & 0x01) != 0;
            const bool rexX = (p[0] & 0x02) != 0;
            const bool rexR = (p[0] & 0x04) != 0;
            const unsigned leaDst = (p[2] >> 3) & 7u;

            if (base == idx && rexB == rexX && base != 4 && base != 5 &&
                (p[4] & 0xF8) == 0x48 && p[5] == 0xC1 && p[6] >= 0xE0 && p[6] <= 0xE7)
            {
                const unsigned shlDst = p[6] & 7u;
                const bool shlRexB = (p[4] & 0x01) != 0;
                const uint8_t sh = p[7];
                if (shlDst == leaDst && shlRexB == rexR && sh >= 1 && sh <= 8)
                {
                    const unsigned factor = 1u + (1u << scaleShift);
                    const unsigned stride = factor << sh;
                    if (ValidBucketStride(stride))
                    {
                        *outStride = stride;
                        if (outLen) *outLen = 8;
                        return true;
                    }
                }
            }
        }

        // Form 2: imul r64, r64, imm8 (e.g. 4C 6B E0 40 -> 0x40)
        if (avail >= 4 && (p[0] & 0xF8) == 0x48 && p[1] == 0x6B && (p[2] & 0xC0) == 0xC0)
        {
            const int8_t imm = static_cast<int8_t>(p[3]);
            if (imm > 0 && ValidBucketStride(static_cast<unsigned>(imm)))
            {
                *outStride = static_cast<unsigned>(imm);
                if (outLen) *outLen = 4;
                return true;
            }
        }

        // Form 3: imul r64, r64, imm32 (e.g. 4C 69 E0 80 00 00 00 -> 0x80)
        if (avail >= 7 && (p[0] & 0xF8) == 0x48 && p[1] == 0x69 && (p[2] & 0xC0) == 0xC0)
        {
            const int32_t imm = ReadI32Le(p + 3);
            if (imm > 0 && ValidBucketStride(static_cast<unsigned>(imm)))
            {
                *outStride = static_cast<unsigned>(imm);
                if (outLen) *outLen = 7;
                return true;
            }
        }

        return false;
    }

    bool ExtractBucketMoveRuleStride(const uint8_t* buf, size_t len, unsigned* outStride)
    {
        if (!buf || !outStride || len < 4) return false;
        *outStride = 0;

        bool sawAnchored = false;
        unsigned anchoredStride = 0;
        bool conflict = false;

        for (size_t i = 0; i < len; ++i)
        {
            unsigned stride = 0;
            size_t insLen = 0;
            if (!DecodeStrideInstruction(buf + i, len - i, &stride, &insLen)) continue;

            // Check following 0..4 bytes for `add r64, [r64 + 0x38]` (kOff_BucketMoveEntry_Rules)
            bool hasAfter = false;
            const size_t afterEnd = std::min(len, i + insLen + 8);
            for (size_t j = i + insLen; j + 4 <= afterEnd; ++j)
            {
                if ((buf[j] & 0xF8) == 0x48 && buf[j + 1] == 0x03 &&
                    (buf[j + 2] & 0xC0) == 0x40 && buf[j + 3] == 0x38)
                {
                    hasAfter = true;
                    break;
                }
            }
            // Check preceding 32 bytes for `cmp [r64 + 0x40], r32` (kOff_BucketMoveEntry_RuleCount)
            bool hasBefore = false;
            const size_t beforeStart = (i > 32) ? (i - 32) : 0;
            for (size_t j = beforeStart; j + 3 <= i; ++j)
            {
                if (buf[j] == 0x39 && buf[j + 2] == 0x40)
                {
                    hasBefore = true;
                    break;
                }
            }

            if (hasAfter || hasBefore)
            {
                if (!sawAnchored)
                {
                    sawAnchored = true;
                    anchoredStride = stride;
                }
                else if (anchoredStride != stride)
                {
                    conflict = true;
                    break;
                }
            }
        }

        if (sawAnchored && !conflict)
        {
            *outStride = anchoredStride;
            return true;
        }
        if (conflict) return false;

        // Short-buffer fallback for standalone instruction unit tests.
        if (len <= 32)
        {
            bool saw = false;
            unsigned found = 0;
            for (size_t i = 0; i < len; ++i)
            {
                unsigned stride = 0;
                size_t insLen = 0;
                if (!DecodeStrideInstruction(buf + i, len - i, &stride, &insLen)) continue;
                if (!saw) { saw = true; found = stride; }
                else if (found != stride) return false;
                i += insLen - 1;
            }
            if (saw)
            {
                *outStride = found;
                return true;
            }
        }
        return false;
    }

    bool DecodeUtf16LabelStubAt(const uint8_t* code, size_t avail, uint64_t instrRva, uint64_t* outTargetRva)
    {
        if (!code || !outTargetRva || avail < 8) return false;
        if (code[0] != 0x48 || code[1] != 0x8D || code[2] != 0x05 || code[7] != 0xC3)
            return false;
        const int32_t disp = ReadI32Le(code + 3);
        const int64_t dest = static_cast<int64_t>(instrRva + 7) + disp;
        if (dest <= 0) return false;
        *outTargetRva = static_cast<uint64_t>(dest);
        return true;
    }

    bool ExtractInteractionGlobalFromCode(const uint8_t* fnCode, size_t len, uint64_t fnRva, uint64_t* outGlobalRva)
    {
        if (!fnCode || !outGlobalRva || len < 11) return false;
        const size_t scanLen = std::min<size_t>(len, 32);
        for (size_t i = 0; i + 11 <= scanLen; ++i)
        {
            if (fnCode[i] == 0x0F && fnCode[i + 1] == 0xB7 && fnCode[i + 2] == 0x51 && fnCode[i + 3] == 0x18 &&
                fnCode[i + 4] == 0x48 && fnCode[i + 5] == 0x8B && fnCode[i + 6] == 0x0D)
            {
                const int32_t disp = ReadI32Le(fnCode + i + 7);
                const int64_t g = static_cast<int64_t>(fnRva + i + 11) + disp;
                if (g > 0)
                {
                    *outGlobalRva = static_cast<uint64_t>(g);
                    return true;
                }
            }
        }
        return false;
    }

    bool ExtractUserManagerGlobalFromHelper(const uint8_t* fnCode, size_t len, uint64_t fnRva, uint64_t* outGlobalRva)
    {
        if (outGlobalRva) *outGlobalRva = 0;
        if (!fnCode || len < 11) return false;
        // Match: 48 8B 0D <disp32>  mov rcx, [rip + UserManager]
        //        48 8B 49 30        mov rcx, [rcx + 0x30]
        for (size_t i = 0; i + 11 <= len; ++i)
        {
            if (fnCode[i] == 0x48 && fnCode[i + 1] == 0x8B && fnCode[i + 2] == 0x0D &&
                fnCode[i + 7] == 0x48 && fnCode[i + 8] == 0x8B && fnCode[i + 9] == 0x49 && fnCode[i + 10] == 0x30)
            {
                const int32_t disp = ReadI32Le(fnCode + i + 3);
                const int64_t tgt  = static_cast<int64_t>(fnRva + i + 7) + disp;
                if (tgt > 0)
                {
                    if (outGlobalRva) *outGlobalRva = static_cast<uint64_t>(tgt);
                    return true;
                }
            }
        }
        return false;
    }

    bool DecodeManagerSetterAndClear(const uint8_t* slot2Buf, size_t slot2Len, uint64_t slot2Rva,
                                     const uint8_t* slot3Buf, size_t slot3Len, uint64_t slot3Rva,
                                     uint64_t* outGlobalRva)
    {
        if (outGlobalRva) *outGlobalRva = 0;
        if (!slot2Buf || slot2Len < 8 || !slot3Buf || slot3Len < 12) return false;
        // slot[2]: 48 89 0D <disp32> C3                 mov [rip + global], rcx; ret
        if (slot2Buf[0] != 0x48 || slot2Buf[1] != 0x89 || slot2Buf[2] != 0x0D || slot2Buf[7] != 0xC3)
            return false;
        // slot[3]: 48 C7 05 <disp32> 00 00 00 00 C3     mov qword ptr [rip + global], 0; ret
        if (slot3Buf[0] != 0x48 || slot3Buf[1] != 0xC7 || slot3Buf[2] != 0x05 ||
            slot3Buf[7] != 0x00 || slot3Buf[8] != 0x00 || slot3Buf[9] != 0x00 || slot3Buf[10] != 0x00 ||
            slot3Buf[11] != 0xC3)
            return false;
        const int64_t g2 = static_cast<int64_t>(slot2Rva + 7)  + ReadI32Le(slot2Buf + 3);
        const int64_t g3 = static_cast<int64_t>(slot3Rva + 11) + ReadI32Le(slot3Buf + 3);
        if (g2 <= 0 || g2 != g3) return false;
        if (outGlobalRva) *outGlobalRva = static_cast<uint64_t>(g2);
        return true;
    }

    bool ExtractFriendlyOffsetsFromCode(const uint8_t* getFriendlyBuf, size_t getFriendlyLen, uint64_t getFriendlyRva,
                                        const uint8_t* getAffinityBuf, size_t getAffinityLen, uint64_t getAffinityRva,
                                        const uint8_t* findAffBuf, size_t findAffLen,
                                        const uint8_t* savePreBuf, size_t savePreLen,
                                        const uint8_t* saveLoopBuf, size_t saveLoopLen,
                                        uint64_t expectedCharTableRva,
                                        BondsLiveLayout* out)
    {
        if (!out || !getFriendlyBuf || getFriendlyLen < 0x70 ||
            !getAffinityBuf || getAffinityLen < 0x84 ||
            !findAffBuf || findAffLen < 0x20 ||
            !savePreBuf || savePreLen < 4 ||
            !saveLoopBuf || saveLoopLen < 0x35)
            return false;

        // 1) GetFriendly:
        //    +0x00: 48 8B 41 68             mov rax, [rcx+0x68]
        //    +0x04: 48 8B B8 <disp32>       mov rdi, [rax+friendlyMgrOff]
        //    +0x18: 48 8B 0D <disp32>       mov rcx, [rip+characterTableGlobal]
        if (getFriendlyBuf[0] != 0x48 || getFriendlyBuf[1] != 0x8B || getFriendlyBuf[2] != 0x41 || getFriendlyBuf[3] != 0x68 ||
            getFriendlyBuf[4] != 0x48 || getFriendlyBuf[5] != 0x8B || getFriendlyBuf[6] != 0xB8 ||
            getFriendlyBuf[0x18] != 0x48 || getFriendlyBuf[0x19] != 0x8B || getFriendlyBuf[0x1A] != 0x0D)
            return false;

        const uint32_t fmOff1 = ReadU32Le(getFriendlyBuf + 7);
        if (fmOff1 < 0x80 || fmOff1 > 0x400 || (fmOff1 & 7u) != 0)
            return false;

        if (expectedCharTableRva != 0)
        {
            const int64_t chr1 = static_cast<int64_t>(getFriendlyRva + 0x18 + 7) + ReadI32Le(getFriendlyBuf + 0x1B);
            if (chr1 <= 0 || static_cast<uint64_t>(chr1) != expectedCharTableRva)
                return false;
        }

        // Extract entryExpOff from `48 8B 58 <imm8>` (`mov rbx, [rax+expOff]`) inside GetFriendly.
        unsigned expOff = 0;
        bool foundExp = false;
        for (size_t i = 0x40; i + 4 <= getFriendlyLen; ++i)
        {
            if (getFriendlyBuf[i] == 0x48 && getFriendlyBuf[i + 1] == 0x8B && getFriendlyBuf[i + 2] == 0x58)
            {
                expOff = getFriendlyBuf[i + 3];
                foundExp = true;
                break;
            }
        }
        if (!foundExp || expOff > 0x40) return false;

        // 2) GetAffinity cross-check:
        //    +0x00: 48 8B 41 68             mov rax, [rcx+0x68]
        //    +0x04: 48 8B B0 <disp32>       mov rsi, [rax+friendlyMgrOff]
        //    +0x17: 48 8B 0D <disp32>       mov rcx, [rip+characterTableGlobal]
        if (getAffinityBuf[0] != 0x48 || getAffinityBuf[1] != 0x8B || getAffinityBuf[2] != 0x41 || getAffinityBuf[3] != 0x68 ||
            getAffinityBuf[4] != 0x48 || getAffinityBuf[5] != 0x8B || getAffinityBuf[6] != 0xB0 ||
            getAffinityBuf[0x17] != 0x48 || getAffinityBuf[0x18] != 0x8B || getAffinityBuf[0x19] != 0x0D)
            return false;

        const uint32_t fmOff2 = ReadU32Le(getAffinityBuf + 7);
        if (fmOff2 != fmOff1) return false;

        if (expectedCharTableRva != 0)
        {
            const int64_t chr2 = static_cast<int64_t>(getAffinityRva + 0x17 + 7) + ReadI32Le(getAffinityBuf + 0x1A);
            if (chr2 <= 0 || static_cast<uint64_t>(chr2) != expectedCharTableRva)
                return false;
        }

        // Cross-check entryExpOff in GetAffinity (`48 8B 58 <imm8>`).
        bool matchedExp2 = false;
        for (size_t i = 0x50; i + 4 <= getAffinityLen; ++i)
        {
            if (getAffinityBuf[i] == 0x48 && getAffinityBuf[i + 1] == 0x8B && getAffinityBuf[i + 2] == 0x58 &&
                getAffinityBuf[i + 3] == expOff)
            {
                matchedExp2 = true;
                break;
            }
        }
        if (!matchedExp2) return false;

        // 3) FindAffinityEntry: `48 C1 E7 05 49 03 7B <imm8>` (`shl rdi, 5; add rdi, [r11+affinityVecOff]`).
        unsigned affVecOff = 0;
        bool foundAffVec = false;
        for (size_t i = 0; i + 8 <= findAffLen; ++i)
        {
            if (findAffBuf[i] == 0x48 && findAffBuf[i + 1] == 0xC1 && findAffBuf[i + 2] == 0xE7 && findAffBuf[i + 3] == 0x05 &&
                findAffBuf[i + 4] == 0x49 && findAffBuf[i + 5] == 0x03 && findAffBuf[i + 6] == 0x7B)
            {
                affVecOff = findAffBuf[i + 7];
                foundAffVec = true;
                break;
            }
        }
        if (!foundAffVec || affVecOff < 0x18 || affVecOff > 0x100 || (affVecOff & 7u) != 0)
            return false;

        // 4) FriendlySave loop:
        //    saveLoopBuf+0x00: 48 8B 78 08 8B 40 10 48 6B F0 <stride> 48 03 F7 48 3B FE
        if (saveLoopBuf[0] != 0x48 || saveLoopBuf[1] != 0x8B || saveLoopBuf[2] != 0x78 || saveLoopBuf[3] != 0x08 ||
            saveLoopBuf[4] != 0x8B || saveLoopBuf[5] != 0x40 || saveLoopBuf[6] != 0x10 ||
            saveLoopBuf[7] != 0x48 || saveLoopBuf[8] != 0x6B || saveLoopBuf[9] != 0xF0 ||
            saveLoopBuf[11] != 0x48 || saveLoopBuf[12] != 0x03 || saveLoopBuf[13] != 0xF7 ||
            saveLoopBuf[14] != 0x48 || saveLoopBuf[15] != 0x3B || saveLoopBuf[16] != 0xFE)
            return false;

        const unsigned stride = saveLoopBuf[10];
        if (stride < 0x20 || stride > 0x200 || (stride & 7u) != 0 || expOff + 8 > stride)
            return false;

        // Extract friendlyMapOff from `4C 8D 7E <imm8>` (`lea r15, [rsi+friendlyMapOff]`) before save loop.
        unsigned mapOff = 0;
        bool foundMapOff = false;
        for (size_t i = 0; i + 4 <= savePreLen; ++i)
        {
            if (savePreBuf[i] == 0x4C && savePreBuf[i + 1] == 0x8D && savePreBuf[i + 2] == 0x7E)
            {
                mapOff = savePreBuf[i + 3];
                foundMapOff = true;
                break;
            }
        }
        if (!foundMapOff || mapOff < 0x10 || mapOff >= affVecOff || (mapOff & 7u) != 0)
            return false;

        // Extract entryRowOff from `0F B7 57 <imm8>` (`movzx edx, word ptr [rdi+rowOff]`) after save loop.
        unsigned rowOff = 0;
        bool foundRowOff = false;
        for (size_t i = 17; i + 4 <= saveLoopLen; ++i)
        {
            if (saveLoopBuf[i] == 0x0F && saveLoopBuf[i + 1] == 0xB7 && saveLoopBuf[i + 2] == 0x57)
            {
                rowOff = saveLoopBuf[i + 3];
                foundRowOff = true;
                break;
            }
        }
        if (!foundRowOff || rowOff + 2 > stride)
            return false;

        out->friendlyMgrOff      = fmOff1;
        out->friendlyMapOff      = mapOff;
        out->affinityVecOff      = affVecOff;
        out->friendlyEntryStride = stride;
        out->friendlyEntryExpOff = expOff;
        out->friendlyEntryRowOff = rowOff;
        out->friendlyValid       = true;
        return true;
    }

    bool ExtractMaritalOffsetsFromCode(const uint8_t* isMarriedPreBuf, size_t isMarriedPreLen,
                                       const uint8_t* isMarriedLoopBuf, size_t isMarriedLoopLen,
                                       const uint8_t* findByRowPreBuf, size_t findByRowPreLen,
                                       const uint8_t* findByRowLoopBuf, size_t findByRowLoopLen,
                                       BondsLiveLayout* out)
    {
        if (!out || !isMarriedPreBuf || isMarriedPreLen < 11 ||
            !isMarriedLoopBuf || isMarriedLoopLen < 0x44 ||
            !findByRowPreBuf || findByRowPreLen < 0x12 ||
            !findByRowLoopBuf || findByRowLoopLen < 0x30)
            return false;

        // 1) IsNpcMarried prologue: `48 8B 41 68 48 8B B8 <disp32>` (mov rdi, [rax+fieldMgrOff]).
        uint32_t fieldOff1 = 0;
        bool foundField1 = false;
        for (size_t i = 0; i + 11 <= isMarriedPreLen; ++i)
        {
            if (isMarriedPreBuf[i] == 0x48 && isMarriedPreBuf[i + 1] == 0x8B &&
                isMarriedPreBuf[i + 2] == 0x41 && isMarriedPreBuf[i + 3] == 0x68 &&
                isMarriedPreBuf[i + 4] == 0x48 && isMarriedPreBuf[i + 5] == 0x8B &&
                isMarriedPreBuf[i + 6] == 0xB8)
            {
                fieldOff1 = ReadU32Le(isMarriedPreBuf + i + 7);
                foundField1 = true;
                break;
            }
        }
        if (!foundField1 || fieldOff1 < 0x80 || fieldOff1 > 0x400 || (fieldOff1 & 7u) != 0)
            return false;

        // 2) IsNpcMarried loop:
        //    +0x00: 4C 8B 87 <ptrOff32>     mov r8, [rdi+ptrOff]
        //    +0x07: 44 8B 8F <cntOff32>     mov r9d, [rdi+cntOff]
        //    +0x0E: 49 C1 E1 04 4D 03 C8 4D 3B C1 74 ?? 49 8B 00 41 8B 48 08 48 6B D1 <stride>
        if (isMarriedLoopBuf[0] != 0x4C || isMarriedLoopBuf[1] != 0x8B || isMarriedLoopBuf[2] != 0x87 ||
            isMarriedLoopBuf[7] != 0x44 || isMarriedLoopBuf[8] != 0x8B || isMarriedLoopBuf[9] != 0x8F ||
            isMarriedLoopBuf[0x0E] != 0x49 || isMarriedLoopBuf[0x0F] != 0xC1 || isMarriedLoopBuf[0x10] != 0xE1 || isMarriedLoopBuf[0x11] != 0x04 ||
            isMarriedLoopBuf[0x21] != 0x48 || isMarriedLoopBuf[0x22] != 0x6B || isMarriedLoopBuf[0x23] != 0xD1)
            return false;

        const uint32_t vecPtr1 = ReadU32Le(isMarriedLoopBuf + 3);
        const uint32_t vecCnt1 = ReadU32Le(isMarriedLoopBuf + 10);
        const unsigned stride1 = isMarriedLoopBuf[0x24];
        if (vecPtr1 < 0x40 || vecPtr1 > 0x1000 || (vecPtr1 & 7u) != 0 || vecCnt1 != vecPtr1 + 8u)
            return false;
        if (stride1 < 0x10 || stride1 > 0x100 || (stride1 & 7u) != 0)
            return false;

        // Extract maritalStateOff from `80 78 <imm8> 02` (`cmp byte ptr [rax+stateOff], 2`).
        unsigned stateOff = 0;
        bool foundState = false;
        for (size_t i = 0x25; i + 4 <= isMarriedLoopLen; ++i)
        {
            if (isMarriedLoopBuf[i] == 0x80 && isMarriedLoopBuf[i + 1] == 0x78 && isMarriedLoopBuf[i + 3] == 0x02)
            {
                stateOff = isMarriedLoopBuf[i + 2];
                foundState = true;
                break;
            }
        }
        if (!foundState || stateOff + 1 > stride1)
            return false;

        // 3) FindMaritalByCharRow prologue cross-check: `4C 8B 98 <fieldOff32>` after `48 8B 41 68`.
        uint32_t fieldOff2 = 0;
        bool foundField2 = false;
        for (size_t i = 0; i + 17 <= findByRowPreLen; ++i)
        {
            if (findByRowPreBuf[i] == 0x48 && findByRowPreBuf[i + 1] == 0x8B &&
                findByRowPreBuf[i + 2] == 0x41 && findByRowPreBuf[i + 3] == 0x68)
            {
                for (size_t j = i + 4; j + 7 <= std::min(findByRowPreLen, i + 24); ++j)
                {
                    if (findByRowPreBuf[j] == 0x4C && findByRowPreBuf[j + 1] == 0x8B && findByRowPreBuf[j + 2] == 0x98)
                    {
                        fieldOff2 = ReadU32Le(findByRowPreBuf + j + 3);
                        foundField2 = true;
                        break;
                    }
                }
                if (foundField2) break;
            }
        }
        if (!foundField2 || fieldOff2 != fieldOff1)
            return false;

        // 4) FindMaritalByCharRow loop cross-check:
        //    +0x00: 41 39 83 <cntOff32>
        //    +0x0D: 49 03 8B <ptrOff32>
        //    +0x1A: 48 6B D1 <stride>
        if (findByRowLoopBuf[0] != 0x41 || findByRowLoopBuf[1] != 0x39 || findByRowLoopBuf[2] != 0x83 ||
            findByRowLoopBuf[0x0D] != 0x49 || findByRowLoopBuf[0x0E] != 0x03 || findByRowLoopBuf[0x0F] != 0x8B ||
            findByRowLoopBuf[0x1A] != 0x48 || findByRowLoopBuf[0x1B] != 0x6B || findByRowLoopBuf[0x1C] != 0xD1)
            return false;

        const uint32_t vecCnt2 = ReadU32Le(findByRowLoopBuf + 3);
        const uint32_t vecPtr2 = ReadU32Le(findByRowLoopBuf + 0x10);
        const unsigned stride2 = findByRowLoopBuf[0x1D];
        if (vecCnt2 != vecCnt1 || vecPtr2 != vecPtr1 || stride2 != stride1)
            return false;

        // Extract maritalCharRowOff from `66 44 3B 40 <imm8>` (`cmp r8w, word ptr [rax+charRowOff]`).
        unsigned rowOff = 0;
        bool foundRow = false;
        for (size_t i = 0x1E; i + 5 <= findByRowLoopLen; ++i)
        {
            if (findByRowLoopBuf[i] == 0x66 && findByRowLoopBuf[i + 1] == 0x44 &&
                findByRowLoopBuf[i + 2] == 0x3B && findByRowLoopBuf[i + 3] == 0x40)
            {
                rowOff = findByRowLoopBuf[i + 4];
                foundRow = true;
                break;
            }
        }
        if (!foundRow || rowOff + 2 > stride1)
            return false;

        out->fieldMgrOff        = fieldOff1;
        out->maritalVecPtrOff   = vecPtr1;
        out->maritalVecCountOff = vecCnt1;
        out->maritalEntryStride = stride1;
        out->maritalCharRowOff  = rowOff;
        out->maritalStateOff    = stateOff;
        out->maritalValid       = true;
        return true;
    }

    // --------------------------------------------------------- ReadOnlyPeImage --
    bool ReadOnlyPeImage::LoadFromMemory(std::vector<uint8_t> bytes, std::string* outErr)
    {
        PeInfo info;
        if (!ParsePeHeader(bytes.data(), bytes.size(), &info))
        {
            if (outErr) *outErr = "invalid PE64 header";
            return false;
        }
        m_bytes = std::move(bytes);
        m_info  = std::move(info);
        return true;
    }

    bool ReadOnlyPeImage::LoadFromFile(const wchar_t* path, std::string* outErr)
    {
        if (!path || !path[0])
        {
            if (outErr) *outErr = "empty path";
            return false;
        }
        HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE)
        {
            if (outErr) *outErr = "cannot open exe file";
            return false;
        }
        LARGE_INTEGER fsz{};
        if (!GetFileSizeEx(h, &fsz) || fsz.QuadPart <= 0 || fsz.QuadPart > 2LL * 1024 * 1024 * 1024)
        {
            CloseHandle(h);
            if (outErr) *outErr = "invalid exe file size";
            return false;
        }
        std::vector<uint8_t> buf(static_cast<size_t>(fsz.QuadPart));
        size_t done = 0;
        while (done < buf.size())
        {
            const DWORD chunk = static_cast<DWORD>(std::min<size_t>(buf.size() - done, 64u * 1024u * 1024u));
            DWORD got = 0;
            if (!ReadFile(h, buf.data() + done, chunk, &got, nullptr) || got == 0)
            {
                CloseHandle(h);
                if (outErr) *outErr = "read failed";
                return false;
            }
            done += got;
        }
        CloseHandle(h);
        return LoadFromMemory(std::move(buf), outErr);
    }

    bool ReadOnlyPeImage::RvaToOffset(uint64_t rva, size_t* outOff) const
    {
        for (const auto& s : m_info.sections)
        {
            if (rva >= s.virtualAddress && rva < static_cast<uint64_t>(s.virtualAddress) + s.rawSize)
            {
                const size_t off = static_cast<size_t>(s.rawPtr) + static_cast<size_t>(rva - s.virtualAddress);
                if (off < m_bytes.size())
                {
                    if (outOff) *outOff = off;
                    return true;
                }
            }
        }
        return false;
    }

    bool ReadOnlyPeImage::IsExecRva(uint64_t rva) const
    {
        for (const auto& s : m_info.sections)
        {
            const uint32_t span = std::max(s.virtualSize, s.rawSize);
            if (rva >= s.virtualAddress && rva < static_cast<uint64_t>(s.virtualAddress) + span)
                return (s.characteristics & IMAGE_SCN_MEM_EXECUTE) != 0;
        }
        return false;
    }

    bool ReadOnlyPeImage::IsWritableDataRva(uint64_t rva) const
    {
        for (const auto& s : m_info.sections)
        {
            const uint32_t span = std::max(s.virtualSize, s.rawSize);
            if (rva >= s.virtualAddress && rva < static_cast<uint64_t>(s.virtualAddress) + span)
                return (s.characteristics & IMAGE_SCN_MEM_WRITE) != 0 &&
                       (s.characteristics & IMAGE_SCN_MEM_EXECUTE) == 0;
        }
        return false;
    }

    bool ReadOnlyPeImage::ReadBytes(uint64_t rva, void* out, size_t n) const
    {
        if (!out || n == 0) return false;
        size_t off = 0;
        if (!RvaToOffset(rva, &off) || off + n > m_bytes.size()) return false;
        memcpy(out, m_bytes.data() + off, n);
        return true;
    }

    bool ReadOnlyPeImage::ReadU64(uint64_t rva, uint64_t* out) const
    {
        return ReadBytes(rva, out, sizeof(uint64_t));
    }

    bool ReadOnlyPeImage::ReadPtrRva(uint64_t rva, uint64_t* outTargetRva) const
    {
        uint64_t va = 0;
        if (!ReadU64(rva, &va)) return false;
        if (va < m_info.imageBase || va >= m_info.imageBase + m_info.sizeOfImage) return false;
        if (outTargetRva) *outTargetRva = va - m_info.imageBase;
        return true;
    }

    bool ReadOnlyPeImage::MatchPatternAtRva(uint64_t rva, const char* pattern) const
    {
        const auto pat = ParsePattern(pattern);
        if (pat.empty()) return false;
        size_t off = 0;
        if (!RvaToOffset(rva, &off) || off + pat.size() > m_bytes.size()) return false;
        return MatchAtRaw(m_bytes.data() + off, m_bytes.size() - off, pat);
    }

    std::vector<uint64_t> ReadOnlyPeImage::FindPatternInExec(const char* pattern, size_t maxHits) const
    {
        std::vector<uint64_t> hits;
        const auto pat = ParsePattern(pattern);
        if (pat.empty()) return hits;

        for (const auto& s : m_info.sections)
        {
            if (!(s.characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
            if (s.rawPtr >= m_bytes.size() || s.rawSize < pat.size()) continue;
            const size_t secEnd = std::min<size_t>(m_bytes.size(), static_cast<size_t>(s.rawPtr) + s.rawSize);
            if (secEnd < s.rawPtr + pat.size()) continue;
            const size_t last = secEnd - pat.size();
            const uint8_t first = pat[0].val;
            const bool firstWild = pat[0].wild;
            for (size_t off = s.rawPtr; off <= last; ++off)
            {
                if (!firstWild && m_bytes[off] != first) continue;
                if (MatchAtRaw(m_bytes.data() + off, secEnd - off, pat))
                {
                    hits.push_back(static_cast<uint64_t>(s.virtualAddress) + (off - s.rawPtr));
                    if (maxHits && hits.size() >= maxHits) return hits;
                }
            }
        }
        return hits;
    }

    uint64_t ReadOnlyPeImage::FindStringInData(const char* exactStr) const
    {
        if (!exactStr || !exactStr[0]) return 0;
        const size_t len = strlen(exactStr);
        for (const auto& s : m_info.sections)
        {
            if (s.characteristics & IMAGE_SCN_MEM_EXECUTE) continue;
            if (s.rawPtr >= m_bytes.size() || s.rawSize < len + 1) continue;
            const size_t secEnd = std::min<size_t>(m_bytes.size(), static_cast<size_t>(s.rawPtr) + s.rawSize);
            for (size_t off = s.rawPtr; off + len + 1 <= secEnd; ++off)
            {
                if (m_bytes[off] != static_cast<uint8_t>(exactStr[0])) continue;
                if (off > s.rawPtr && m_bytes[off - 1] != 0) continue;
                if (memcmp(m_bytes.data() + off, exactStr, len + 1) == 0)
                    return static_cast<uint64_t>(s.virtualAddress) + (off - s.rawPtr);
            }
        }
        return 0;
    }

    std::vector<uint64_t> ReadOnlyPeImage::FindRttiVtables(const char* decoratedName, size_t maxOut) const
    {
        std::vector<uint64_t> out;
        if (!decoratedName || !decoratedName[0]) return out;
        const size_t nameLen = strlen(decoratedName);

        // 1. Find TypeDescriptor name string (+0x10 inside TypeDescriptor)
        std::vector<uint32_t> tdRvas;
        for (const auto& s : m_info.sections)
        {
            if (s.characteristics & IMAGE_SCN_MEM_EXECUTE) continue;
            if (s.rawPtr >= m_bytes.size() || s.rawSize < nameLen + 1) continue;
            const size_t secEnd = std::min<size_t>(m_bytes.size(), static_cast<size_t>(s.rawPtr) + s.rawSize);
            for (size_t off = s.rawPtr; off + nameLen + 1 <= secEnd; ++off)
            {
                if (m_bytes[off] != static_cast<uint8_t>(decoratedName[0])) continue;
                if (memcmp(m_bytes.data() + off, decoratedName, nameLen + 1) == 0)
                {
                    const uint64_t strRva = static_cast<uint64_t>(s.virtualAddress) + (off - s.rawPtr);
                    if (strRva >= 0x10)
                        tdRvas.push_back(static_cast<uint32_t>(strRva - 0x10));
                }
            }
        }
        if (tdRvas.empty()) return out;

        // 2. Find CompleteObjectLocator referencing that TypeDescriptor (signature==1, offset==0, pTD at +0x0C)
        std::vector<uint64_t> colVas;
        for (const auto& s : m_info.sections)
        {
            if (s.characteristics & IMAGE_SCN_MEM_EXECUTE) continue;
            if (s.rawPtr >= m_bytes.size() || s.rawSize < 0x18) continue;
            const size_t secEnd = std::min<size_t>(m_bytes.size(), static_cast<size_t>(s.rawPtr) + s.rawSize);
            const size_t start = (s.rawPtr + 3u) & ~3u;
            for (size_t off = start; off + 0x18 <= secEnd; off += 4)
            {
                const uint32_t sig = ReadU32Le(m_bytes.data() + off);
                if (sig != 1) continue;
                const uint32_t vOff = ReadU32Le(m_bytes.data() + off + 4);
                if (vOff != 0) continue;
                const uint32_t tdRef = ReadU32Le(m_bytes.data() + off + 0x0C);
                if (std::find(tdRvas.begin(), tdRvas.end(), tdRef) == tdRvas.end()) continue;
                const uint64_t colRva = static_cast<uint64_t>(s.virtualAddress) + (off - s.rawPtr);
                const uint32_t selfRef = ReadU32Le(m_bytes.data() + off + 0x14);
                if (selfRef == colRva)
                    colVas.push_back(m_info.imageBase + colRva);
            }
        }
        if (colVas.empty()) return out;

        // 3. Find vtable pointer immediately after each COL pointer.
        for (const auto& s : m_info.sections)
        {
            if (s.characteristics & IMAGE_SCN_MEM_EXECUTE) continue;
            if (s.rawPtr >= m_bytes.size() || s.rawSize < 16) continue;
            const size_t secEnd = std::min<size_t>(m_bytes.size(), static_cast<size_t>(s.rawPtr) + s.rawSize);
            const size_t start = (s.rawPtr + 7u) & ~7u;
            for (size_t off = start; off + 16 <= secEnd; off += 8)
            {
                const uint64_t q = ReadU64Le(m_bytes.data() + off);
                if (std::find(colVas.begin(), colVas.end(), q) == colVas.end()) continue;
                const uint64_t vtRva = static_cast<uint64_t>(s.virtualAddress) + (off - s.rawPtr) + 8;
                uint64_t slot0Rva = 0;
                if (ReadPtrRva(vtRva, &slot0Rva) && IsExecRva(slot0Rva))
                {
                    out.push_back(vtRva);
                    if (maxOut && out.size() >= maxOut) return out;
                }
            }
        }
        return out;
    }

    std::vector<uint64_t> ReadOnlyPeImage::FindVtablesBySlot(unsigned slotIndex, uint64_t targetRva, size_t maxOut) const
    {
        std::vector<uint64_t> out;
        const uint64_t needle = m_info.imageBase + targetRva;
        const uint64_t slotBytes = static_cast<uint64_t>(slotIndex) * 8ull;
        for (const auto& s : m_info.sections)
        {
            if (s.characteristics & IMAGE_SCN_MEM_EXECUTE) continue;
            if (s.rawPtr >= m_bytes.size() || s.rawSize < 16) continue;
            const size_t secEnd = std::min<size_t>(m_bytes.size(), static_cast<size_t>(s.rawPtr) + s.rawSize);
            const size_t start = (s.rawPtr + 7u) & ~7u;
            for (size_t off = start; off + 8 <= secEnd; off += 8)
            {
                if (ReadU64Le(m_bytes.data() + off) != needle) continue;
                const uint64_t slotRva = static_cast<uint64_t>(s.virtualAddress) + (off - s.rawPtr);
                if (slotRva < slotBytes) continue;
                const uint64_t vtRva = slotRva - slotBytes;
                uint64_t slot0Rva = 0;
                if (ReadPtrRva(vtRva, &slot0Rva) && IsExecRva(slot0Rva))
                {
                    out.push_back(vtRva);
                    if (maxOut && out.size() >= maxOut) return out;
                }
            }
        }
        return out;
    }

    bool ReadOnlyPeImage::FindConditionByLabelInImage(const char* label,
                                                      uint64_t* outCondFnRva,
                                                      uint64_t* outLabelSlotRva,
                                                      uint64_t* outStubRva,
                                                      uint64_t* outStrRva) const
    {
        if (outCondFnRva) *outCondFnRva = 0;
        if (outLabelSlotRva) *outLabelSlotRva = 0;
        if (outStubRva) *outStubRva = 0;
        if (outStrRva) *outStrRva = 0;
        if (!label || !label[0]) return false;

        const size_t lLen = strlen(label);
        if (lLen > 64) return false;
        std::vector<uint8_t> needle((lLen + 1) * 2, 0);
        for (size_t i = 0; i < lLen; ++i)
            needle[i * 2] = static_cast<uint8_t>(label[i]);

        // 1. Collect UTF-16 string start RVAs ending with `label\0` in data sections.
        std::vector<uint64_t> strStarts;
        for (const auto& s : m_info.sections)
        {
            if (s.characteristics & IMAGE_SCN_MEM_EXECUTE) continue;
            if (s.rawPtr >= m_bytes.size() || s.rawSize < needle.size()) continue;
            const size_t secEnd = std::min<size_t>(m_bytes.size(), static_cast<size_t>(s.rawPtr) + s.rawSize);
            for (size_t off = s.rawPtr; off + needle.size() <= secEnd; off += 2)
            {
                if (m_bytes[off] != needle[0] || m_bytes[off + 1] != 0) continue;
                if (memcmp(m_bytes.data() + off, needle.data(), needle.size()) != 0) continue;
                size_t st = off;
                for (int k = 0; k < 256 && st >= s.rawPtr + 2; ++k)
                {
                    if (m_bytes[st - 2] == 0 && m_bytes[st - 1] == 0) break;
                    st -= 2;
                }
                const uint64_t stRva = static_cast<uint64_t>(s.virtualAddress) + (st - s.rawPtr);
                if (std::find(strStarts.begin(), strStarts.end(), stRva) == strStarts.end())
                    strStarts.push_back(stRva);
            }
        }
        if (strStarts.empty()) return false;

        // 2. Find unique `48 8D 05 <disp32> C3` stub pointing at any candidate start.
        std::vector<uint64_t> stubs;
        for (const auto& s : m_info.sections)
        {
            if (!(s.characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
            if (s.rawPtr >= m_bytes.size() || s.rawSize < 8) continue;
            const size_t secEnd = std::min<size_t>(m_bytes.size(), static_cast<size_t>(s.rawPtr) + s.rawSize);
            for (size_t off = s.rawPtr; off + 8 <= secEnd; ++off)
            {
                if (m_bytes[off] != 0x48 || m_bytes[off + 1] != 0x8D || m_bytes[off + 2] != 0x05 || m_bytes[off + 7] != 0xC3)
                    continue;
                const uint64_t instrRva = static_cast<uint64_t>(s.virtualAddress) + (off - s.rawPtr);
                uint64_t dest = 0;
                if (!DecodeUtf16LabelStubAt(m_bytes.data() + off, secEnd - off, instrRva, &dest)) continue;
                if (std::find(strStarts.begin(), strStarts.end(), dest) != strStarts.end())
                    stubs.push_back(instrRva);
            }
        }
        if (stubs.size() != 1) return false;

        // 3. Find unique 8-byte aligned vtable slot pointing at that stub.
        const uint64_t needleVa = m_info.imageBase + stubs[0];
        uint64_t foundSlot = 0;
        int nSlot = 0;
        for (const auto& s : m_info.sections)
        {
            if (s.characteristics & IMAGE_SCN_MEM_EXECUTE) continue;
            if (s.rawPtr >= m_bytes.size() || s.rawSize < 24) continue;
            const size_t secEnd = std::min<size_t>(m_bytes.size(), static_cast<size_t>(s.rawPtr) + s.rawSize);
            const size_t start = (s.rawPtr + 7u) & ~7u;
            for (size_t off = start + 8; off + 16 <= secEnd; off += 8)
            {
                if (ReadU64Le(m_bytes.data() + off) != needleVa) continue;
                const uint64_t slotRva = static_cast<uint64_t>(s.virtualAddress) + (off - s.rawPtr);
                uint64_t prevFn = 0, nextFn = 0;
                if (!ReadPtrRva(slotRva - 8, &prevFn) || !IsExecRva(prevFn)) continue;
                if (!ReadPtrRva(slotRva + 8, &nextFn) || !IsExecRva(nextFn)) continue;
                foundSlot = slotRva;
                ++nSlot;
            }
        }
        if (nSlot != 1) return false;

        uint64_t targetFnRva = 0;
        if (!ReadPtrRva(foundSlot + 8, &targetFnRva) || !IsExecRva(targetFnRva)) return false;

        if (outCondFnRva) *outCondFnRva = targetFnRva;
        if (outLabelSlotRva) *outLabelSlotRva = foundSlot;
        if (outStubRva) *outStubRva = stubs[0];
        if (outStrRva) *outStrRva = strStarts[0];
        return true;
    }

    bool ReadOnlyPeImage::InteractionGlobalFromHasSlotInImage(uint64_t labelSlotRva, uint64_t* outGlobalRva) const
    {
        if (outGlobalRva) *outGlobalRva = 0;
        if (!labelSlotRva || labelSlotRva < 5 * 8) return false;
        uint64_t fnRva = 0;
        if (!ReadPtrRva(labelSlotRva - 5 * 8, &fnRva) || !IsExecRva(fnRva)) return false;
        uint8_t b[32] = {};
        if (!ReadBytes(fnRva, b, sizeof b)) return false;
        uint64_t g = 0;
        if (!ExtractInteractionGlobalFromCode(b, sizeof b, fnRva, &g)) return false;
        if (!IsWritableDataRva(g)) return false;
        if (outGlobalRva) *outGlobalRva = g;
        return true;
    }

    uint64_t ReadOnlyPeImage::FindTableGlobalByStringXrefInImage(const char* tableName, uint64_t excludeRva, int* outVotes) const
    {
        if (outVotes) *outVotes = 0;
        const uint64_t strRva = FindStringInData(tableName);
        if (!strRva) return 0;

        struct VoteStats { int unique = 0; int raw = 0; size_t minDist = SIZE_MAX; };
        std::unordered_map<uint64_t, VoteStats> votes;
        for (const auto& s : m_info.sections)
        {
            if (!(s.characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
            if (s.rawPtr >= m_bytes.size() || s.rawSize < 7) continue;
            const size_t secEnd = std::min<size_t>(m_bytes.size(), static_cast<size_t>(s.rawPtr) + s.rawSize);
            for (size_t off = s.rawPtr; off + 7 <= secEnd; ++off)
            {
                if (m_bytes[off] != 0x48 || m_bytes[off + 1] != 0x8D || m_bytes[off + 2] != 0x05)
                    continue;
                const uint64_t rva = static_cast<uint64_t>(s.virtualAddress) + (off - s.rawPtr);
                const int64_t dest = static_cast<int64_t>(rva + 7) + ReadI32Le(m_bytes.data() + off + 3);
                if (static_cast<uint64_t>(dest) != strRva) continue;

                const size_t winStart = (off > s.rawPtr + 0x60) ? (off - 0x60) : s.rawPtr;
                std::vector<uint64_t> seen;
                for (size_t p = winStart; p + 7 <= off; ++p)
                {
                    if (m_bytes[p] != 0x48 || m_bytes[p + 1] != 0x8B || m_bytes[p + 2] != 0x0D) continue;
                    // Skip default-empty-row fallback pointer loads (`test rax, rax` immediately after).
                    if (p + 10 <= secEnd && m_bytes[p + 7] == 0x48 && m_bytes[p + 8] == 0x85 && m_bytes[p + 9] == 0xC0)
                        continue;
                    const uint64_t prva = static_cast<uint64_t>(s.virtualAddress) + (p - s.rawPtr);
                    const int64_t gSigned = static_cast<int64_t>(prva + 7) + ReadI32Le(m_bytes.data() + p + 3);
                    if (gSigned <= 0) continue;
                    const uint64_t g = static_cast<uint64_t>(gSigned);
                    if (g == excludeRva || !IsWritableDataRva(g)) continue;
                    VoteStats& st = votes[g];
                    ++st.raw;
                    const size_t dist = off - p;
                    if (dist < st.minDist) st.minDist = dist;
                    if (std::find(seen.begin(), seen.end(), g) == seen.end())
                    {
                        seen.push_back(g);
                        ++st.unique;
                    }
                }
            }
        }
        uint64_t best = 0;
        VoteStats bestSt{};
        for (const auto& [g, st] : votes)
        {
            if (st.unique > bestSt.unique ||
                (st.unique == bestSt.unique && st.raw > bestSt.raw) ||
                (st.unique == bestSt.unique && st.raw == bestSt.raw && st.minDist < bestSt.minDist))
            {
                best = g;
                bestSt = st;
            }
        }
        if (outVotes) *outVotes = bestSt.unique;
        return best;
    }

    bool ReadOnlyPeImage::FindTableGlobalByVtableSlotInImage(const char* tableName,
                                                             uint64_t* outGlobalRva,
                                                             uint64_t* outSlot4FnRva,
                                                             uint64_t* outSlot2FnRva) const
    {
        if (outGlobalRva)  *outGlobalRva  = 0;
        if (outSlot4FnRva) *outSlot4FnRva = 0;
        if (outSlot2FnRva) *outSlot2FnRva = 0;
        if (!tableName || !tableName[0]) return false;

        const uint64_t strRva = FindStringInData(tableName);
        if (!strRva) return false;

        uint64_t foundGlobal = 0;
        uint64_t foundSlot4  = 0;
        uint64_t foundSlot2  = 0;

        for (const auto& s : m_info.sections)
        {
            if (!(s.characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
            if (s.rawPtr >= m_bytes.size() || s.rawSize < 7) continue;
            const size_t secEnd = std::min<size_t>(m_bytes.size(), static_cast<size_t>(s.rawPtr) + s.rawSize);
            for (size_t off = s.rawPtr; off + 7 <= secEnd; ++off)
            {
                // Match `4C 8D 05 <disp32>` (`lea r8, [rip + tableName]`).
                if (m_bytes[off] != 0x4C || m_bytes[off + 1] != 0x8D || m_bytes[off + 2] != 0x05)
                    continue;
                const uint64_t rva = static_cast<uint64_t>(s.virtualAddress) + (off - s.rawPtr);
                const int64_t dest = static_cast<int64_t>(rva + 7) + ReadI32Le(m_bytes.data() + off + 3);
                if (static_cast<uint64_t>(dest) != strRva) continue;

                // Walk backward to the `CC CC` function boundary (up to 0x100 bytes).
                uint64_t fnRva = 0;
                const size_t maxBack = std::min<size_t>(0x100, off - s.rawPtr);
                for (size_t back = 1; back <= maxBack; ++back)
                {
                    const size_t p = off - back;
                    if (p < static_cast<size_t>(s.rawPtr) + 2) break;
                    if (m_bytes[p - 1] == 0xCC && m_bytes[p - 2] == 0xCC && m_bytes[p] != 0xCC)
                    {
                        fnRva = static_cast<uint64_t>(s.virtualAddress) + (p - s.rawPtr);
                        break;
                    }
                }
                if (!fnRva) continue;

                const auto vts = FindVtablesBySlot(sig::kVtSlot_ManagerHeaderLoad, fnRva, 16);
                for (uint64_t vtRva : vts)
                {
                    uint64_t slot2Rva = 0, slot3Rva = 0;
                    if (!ReadPtrRva(vtRva + sig::kVtSlot_ManagerSetter * 8ull, &slot2Rva) || !IsExecRva(slot2Rva))
                        continue;
                    if (!ReadPtrRva(vtRva + sig::kVtSlot_ManagerClear * 8ull, &slot3Rva) || !IsExecRva(slot3Rva))
                        continue;
                    uint8_t s2[8] = {}, s3[12] = {};
                    if (!ReadBytes(slot2Rva, s2, sizeof s2) || !ReadBytes(slot3Rva, s3, sizeof s3))
                        continue;
                    uint64_t gRva = 0;
                    if (!DecodeManagerSetterAndClear(s2, sizeof s2, slot2Rva, s3, sizeof s3, slot3Rva, &gRva))
                        continue;
                    if (!IsWritableDataRva(gRva)) continue;
                    if (foundGlobal && foundGlobal != gRva)
                        return false; // ambiguous — fail closed
                    foundGlobal = gRva;
                    foundSlot4  = fnRva;
                    foundSlot2  = slot2Rva;
                }
            }
        }
        if (!foundGlobal) return false;
        if (outGlobalRva)  *outGlobalRva  = foundGlobal;
        if (outSlot4FnRva) *outSlot4FnRva = foundSlot4;
        if (outSlot2FnRva) *outSlot2FnRva = foundSlot2;
        return true;
    }

    bool ReadOnlyPeImage::FindUserManagerGlobalInImage(uint64_t* outGlobalRva,
                                                       uint64_t* outSlotFnRva,
                                                       uint64_t* outHelperRva) const
    {
        if (outGlobalRva) *outGlobalRva = 0;
        if (outSlotFnRva) *outSlotFnRva = 0;
        if (outHelperRva) *outHelperRva = 0;

        const uint64_t strRva = FindStringInData(sig::kStr_HorseStableUi);
        if (!strRva) return false;

        // 1. Find static-init thunk loading `UIGamePlayControlRootHorseStable` into rdx (`48 8D 15`),
        //    followed within 28 bytes by `lea rcx, [rip + nameSymGlobal]` (`48 8D 0D`).
        std::vector<uint64_t> symGlobals;
        for (const auto& s : m_info.sections)
        {
            if (!(s.characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
            if (s.rawPtr >= m_bytes.size() || s.rawSize < 32) continue;
            const size_t secEnd = std::min<size_t>(m_bytes.size(), static_cast<size_t>(s.rawPtr) + s.rawSize);
            for (size_t off = s.rawPtr; off + 32 <= secEnd; ++off)
            {
                if (m_bytes[off] != 0x48 || m_bytes[off + 1] != 0x8D || m_bytes[off + 2] != 0x15) continue;
                const uint64_t rva = static_cast<uint64_t>(s.virtualAddress) + (off - s.rawPtr);
                const int64_t tgt = static_cast<int64_t>(rva + 7) + ReadI32Le(m_bytes.data() + off + 3);
                if (static_cast<uint64_t>(tgt) != strRva) continue;
                for (size_t k = off + 7; k + 7 <= off + 32; ++k)
                {
                    if (m_bytes[k] != 0x48 || m_bytes[k + 1] != 0x8D || m_bytes[k + 2] != 0x0D) continue;
                    const uint64_t krva = static_cast<uint64_t>(s.virtualAddress) + (k - s.rawPtr);
                    const int64_t g = static_cast<int64_t>(krva + 7) + ReadI32Le(m_bytes.data() + k + 3);
                    if (g > 0 && IsWritableDataRva(static_cast<uint64_t>(g)))
                        symGlobals.push_back(static_cast<uint64_t>(g));
                }
            }
        }
        if (symGlobals.empty()) return false;

        // 2. Find `lea rax, [rip + nameSymGlobal]; ret` (`48 8D 05 <disp32> C3`) getter stub.
        std::vector<uint64_t> stubs;
        for (const auto& s : m_info.sections)
        {
            if (!(s.characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
            if (s.rawPtr >= m_bytes.size() || s.rawSize < 8) continue;
            const size_t secEnd = std::min<size_t>(m_bytes.size(), static_cast<size_t>(s.rawPtr) + s.rawSize);
            for (size_t off = s.rawPtr; off + 8 <= secEnd; ++off)
            {
                if (m_bytes[off] != 0x48 || m_bytes[off + 1] != 0x8D || m_bytes[off + 2] != 0x05 || m_bytes[off + 7] != 0xC3)
                    continue;
                const uint64_t rva = static_cast<uint64_t>(s.virtualAddress) + (off - s.rawPtr);
                const int64_t tgt = static_cast<int64_t>(rva + 7) + ReadI32Le(m_bytes.data() + off + 3);
                if (tgt > 0 && std::find(symGlobals.begin(), symGlobals.end(), static_cast<uint64_t>(tgt)) != symGlobals.end())
                    stubs.push_back(rva);
            }
        }
        if (stubs.empty()) return false;

        auto collectCalls = [&](uint64_t fnRva, size_t maxBytes) {
            std::vector<uint64_t> calls;
            uint8_t buf[0x80] = {};
            const size_t n = std::min<size_t>(maxBytes, sizeof buf);
            if (!ReadBytes(fnRva, buf, n)) return calls;
            for (size_t i = 0; i + 5 <= n; ++i)
            {
                if (buf[i] != 0xE8) continue;
                const int64_t tgt = static_cast<int64_t>(fnRva + i + 5) + ReadI32Le(buf + i + 1);
                if (tgt > 0 && IsExecRva(static_cast<uint64_t>(tgt)))
                    calls.push_back(static_cast<uint64_t>(tgt));
            }
            return calls;
        };

        // 3. Find vtable holding the getter stub, walk back to slot 0, inspect slot 17 (fallback 27).
        for (uint64_t stubRva : stubs)
        {
            const uint64_t needle = m_info.imageBase + stubRva;
            for (const auto& s : m_info.sections)
            {
                if (s.characteristics & IMAGE_SCN_MEM_EXECUTE) continue;
                if (s.rawPtr >= m_bytes.size() || s.rawSize < 16) continue;
                const size_t secEnd = std::min<size_t>(m_bytes.size(), static_cast<size_t>(s.rawPtr) + s.rawSize);
                const size_t start = (s.rawPtr + 7u) & ~7u;
                for (size_t off = start; off + 8 <= secEnd; off += 8)
                {
                    if (ReadU64Le(m_bytes.data() + off) != needle) continue;
                    const uint64_t slotRva = static_cast<uint64_t>(s.virtualAddress) + (off - s.rawPtr);
                    uint64_t vtRva = slotRva;
                    for (unsigned back = 0; back < 128 && vtRva >= 8; ++back)
                    {
                        uint64_t prevFn = 0;
                        if (!ReadPtrRva(vtRva - 8, &prevFn) || !IsExecRva(prevFn)) break;
                        vtRva -= 8;
                    }
                    const unsigned trySlots[2] = { sig::kVtSlot_HorseStable_Refresh, sig::kVtSlot_HorseStable_RefreshAlt };
                    for (unsigned sl : trySlots)
                    {
                        uint64_t slotFn = 0;
                        if (!ReadPtrRva(vtRva + static_cast<uint64_t>(sl) * 8, &slotFn) || !IsExecRva(slotFn))
                            continue;
                        for (uint64_t c1 : collectCalls(slotFn, 0x80))
                        {
                            for (uint64_t c2 : collectCalls(c1, 0x80))
                            {
                                uint8_t hbuf[0x60] = {};
                                uint64_t gRva = 0;
                                if (ReadBytes(c2, hbuf, sizeof hbuf) &&
                                    ExtractUserManagerGlobalFromHelper(hbuf, sizeof hbuf, c2, &gRva) &&
                                    IsWritableDataRva(gRva))
                                {
                                    if (outGlobalRva) *outGlobalRva = gRva;
                                    if (outSlotFnRva) *outSlotFnRva = slotFn;
                                    if (outHelperRva) *outHelperRva = c2;
                                    return true;
                                }
                            }
                        }
                    }
                }
            }
        }
        return false;
    }

    bool ReadOnlyPeImage::FindBondsLiveLayoutInImage(uint64_t expectedCharTableRva, BondsLiveLayout* out) const
    {
        if (!out) return false;
        *out = {};

        // 1) FriendlyManager layout
        const auto gfHits = FindPatternInExec(sig::kSig_BondsGetFriendly, 4);
        const auto gaHits = FindPatternInExec(sig::kSig_BondsGetAffinity, 4);
        const auto svHits = FindPatternInExec(sig::kSig_BondsFriendlySaveLoop, 4);
        if (gfHits.size() == 1 && gaHits.size() == 1 && svHits.size() == 1)
        {
            uint8_t gfBuf[0x80] = {}, gaBuf[0x90] = {}, faBuf[0x120] = {}, svPre[0x80] = {}, svBuf[0x48] = {};
            if (ReadBytes(gfHits[0], gfBuf, sizeof gfBuf) &&
                ReadBytes(gaHits[0], gaBuf, sizeof gaBuf) &&
                svHits[0] >= sizeof svPre &&
                ReadBytes(svHits[0] - sizeof svPre, svPre, sizeof svPre) &&
                ReadBytes(svHits[0], svBuf, sizeof svBuf))
            {
                // Resolve FindAffinityEntry callee from `48 8B CE E8 <rel32>` inside GetAffinity.
                uint64_t findAffRva = 0;
                for (size_t i = 0x48; i + 8 <= sizeof gaBuf; ++i)
                {
                    if (gaBuf[i] == 0x48 && gaBuf[i + 1] == 0x8B && gaBuf[i + 2] == 0xCE && gaBuf[i + 3] == 0xE8)
                    {
                        const int64_t tgt = static_cast<int64_t>(gaHits[0] + i + 8) + ReadI32Le(gaBuf + i + 4);
                        if (tgt > 0 && IsExecRva(static_cast<uint64_t>(tgt)))
                            findAffRva = static_cast<uint64_t>(tgt);
                        break;
                    }
                }
                if (findAffRva && ReadBytes(findAffRva, faBuf, sizeof faBuf))
                {
                    ExtractFriendlyOffsetsFromCode(gfBuf, sizeof gfBuf, gfHits[0],
                                                   gaBuf, sizeof gaBuf, gaHits[0],
                                                   faBuf, sizeof faBuf,
                                                   svPre, sizeof svPre,
                                                   svBuf, sizeof svBuf,
                                                   expectedCharTableRva, out);
                }
            }
        }

        // 2) FieldManager marital layout
        const auto imHits = FindPatternInExec(sig::kSig_BondsIsNpcMarriedLoop, 4);
        const auto fmHits = FindPatternInExec(sig::kSig_BondsFindMaritalByRowLoop, 4);
        if (imHits.size() == 1 && fmHits.size() == 1)
        {
            uint8_t imPre[0x78] = {}, imLoop[0x50] = {}, fmPre[0x78] = {}, fmLoop[0x40] = {};
            if (imHits[0] >= sizeof imPre && fmHits[0] >= sizeof fmPre &&
                ReadBytes(imHits[0] - sizeof imPre, imPre, sizeof imPre) &&
                ReadBytes(imHits[0], imLoop, sizeof imLoop) &&
                ReadBytes(fmHits[0] - sizeof fmPre, fmPre, sizeof fmPre) &&
                ReadBytes(fmHits[0], fmLoop, sizeof fmLoop))
            {
                ExtractMaritalOffsetsFromCode(imPre, sizeof imPre, imLoop, sizeof imLoop,
                                              fmPre, sizeof fmPre, fmLoop, sizeof fmLoop, out);
            }
        }

        return out->friendlyValid || out->maritalValid;
    }

    // ------------------------------------------------------ Offline exe probe --
    int RunOfflineExeProbe(const wchar_t* exePath)
    {
        ReadOnlyPeImage img;
        std::string err;
        if (!img.LoadFromFile(exePath, &err))
        {
            printf("FAIL  exe load: %s\n", err.c_str());
            return 1;
        }
        printf("PE    TimeDateStamp=0x%08X SizeOfImage=0x%08X ImageBase=0x%llX sections=%zu\n",
               img.Info().timeDateStamp, img.Info().sizeOfImage,
               static_cast<unsigned long long>(img.Info().imageBase),
               img.Info().sections.size());

        int fails = 0;
        auto printRow = [&](const char* name, const char* st, const char* detail) {
            printf("%-26s %-8s %s\n", name, st, detail);
            if (strcmp(st, "FAIL") == 0) ++fails;
        };

        // 1. WorldMap vtable
        {
            const auto updHits = img.FindPatternInExec(sig::kSig_WorldMapUpdate, 4);
            uint64_t wmVt = 0, wmDtor = 0;
            const char* src = "none";
            if (updHits.size() == 1)
            {
                const uint64_t upd = updHits[0];
                auto tryVts = [&](const std::vector<uint64_t>& vts, const char* tag) {
                    int m = 0; uint64_t vt = 0, dt = 0;
                    for (uint64_t v : vts)
                    {
                        uint64_t s0 = 0, s36 = 0;
                        if (!img.ReadPtrRva(v + 36 * 8, &s36) || s36 != upd) continue;
                        if (!img.ReadPtrRva(v, &s0) || !img.MatchPatternAtRva(s0, sig::kSig_WorldMapScalarDtor)) continue;
                        vt = v; dt = s0; ++m;
                    }
                    if (m == 1) { wmVt = vt; wmDtor = dt; src = tag; return true; }
                    return false;
                };
                const auto rttiVts = img.FindRttiVtables(".?AVUIGamePlayControlRootWorldMap@uiCommonScript@pa@@", 8);
                if (!tryVts(rttiVts, "RTTI"))
                {
                    const auto s36Vts = img.FindVtablesBySlot(36, upd, 16);
                    tryVts(s36Vts, "slot36");
                }
            }
            char d[128] = {};
            if (wmVt && wmDtor)
            {
                snprintf(d, sizeof d, "src=%s vt=+0x%llX slot0=+0x%llX slot36=+0x%llX",
                         src, (unsigned long long)wmVt, (unsigned long long)wmDtor, (unsigned long long)updHits[0]);
                printRow("WorldMap vtable", "OK", d);
            }
            else
            {
                snprintf(d, sizeof d, "updateHits=%zu", updHits.size());
                printRow("WorldMap vtable", "FAIL", d);
            }
        }

        // 2. inventory-type table anchors
        uint64_t bucketTblRva = 0;
        {
            const auto cmto = img.FindPatternInExec(sig::kSig_ClientMoveToOtherInv, 4);
            if (cmto.size() == 1)
            {
                uint8_t ins[7] = {};
                if (img.ReadBytes(cmto[0] + sig::kOff_ClientMoveToOther_TableSite, ins, sizeof ins) &&
                    ins[0] == 0x48 && ins[1] == 0x8B && ins[2] == 0x0D)
                {
                    const int64_t t = static_cast<int64_t>(cmto[0] + sig::kOff_ClientMoveToOther_TableSite + 7) + ReadI32Le(ins + 3);
                    if (t > 0 && img.IsWritableDataRva(static_cast<uint64_t>(t)))
                        bucketTblRva = static_cast<uint64_t>(t);
                }
            }
            const auto tg = img.FindPatternInExec(sig::kSig_TableGetter3840, 2);
            const auto invRtti = img.FindRttiVtables(sig::kRtti_InventoryInfoManager, 4);
            int gimVotes = 0, itemVotes = 0;
            const uint64_t gimG  = img.FindTableGlobalByStringXrefInImage(sig::kStr_GimmickInfoTable, 0, &gimVotes);
            const uint64_t itemG = img.FindTableGlobalByStringXrefInImage(sig::kStr_ItemInfoTable, gimG, &itemVotes);
            char d[160] = {};
            if (!tg.empty() && !invRtti.empty())
            {
                snprintf(d, sizeof d, "RTTI vt=+0x%llX", (unsigned long long)invRtti[0]);
                printRow("inventory-type table", "OK", d);
            }
            else if (!tg.empty() && (gimG || itemG || bucketTblRva))
            {
                snprintf(d, sizeof d, "anchors gim=+0x%llX(%d) item=+0x%llX(%d) bucket=+0x%llX",
                         (unsigned long long)gimG, gimVotes, (unsigned long long)itemG, itemVotes,
                         (unsigned long long)bucketTblRva);
                printRow("inventory-type table", "FALLBACK", d);
            }
            else
            {
                snprintf(d, sizeof d, "tg3840=%zu anchors=0", tg.size());
                printRow("inventory-type table", "FAIL", d);
            }
        }

        // 3. Warehouse2 (kOff_Wh2_*)
        {
            const auto updHits = img.FindPatternInExec(sig::kSig_Warehouse2Update, 4);
            const auto openHits = img.FindPatternInExec(sig::kSig_Warehouse2Open, 4);
            uint64_t whVt = 0, whDtor = 0, whOpen = 0, whClose = 0;
            Wh2Offsets off{};
            if (updHits.size() == 1)
            {
                const uint64_t upd = updHits[0];
                auto tryVts = [&](const std::vector<uint64_t>& vts) {
                    int m = 0; uint64_t vt = 0, dt = 0;
                    for (uint64_t v : vts)
                    {
                        uint64_t s0 = 0, s36 = 0;
                        if (!img.ReadPtrRva(v + 36 * 8, &s36) || s36 != upd) continue;
                        if (!img.ReadPtrRva(v, &s0) || !img.MatchPatternAtRva(s0, sig::kSig_Warehouse2ScalarDtor)) continue;
                        vt = v; dt = s0; ++m;
                    }
                    if (m == 1) { whVt = vt; whDtor = dt; return true; }
                    return false;
                };
                const auto rttiVts = img.FindRttiVtables(sig::kRtti_Warehouse2Root, 8);
                if (!tryVts(rttiVts))
                    tryVts(img.FindVtablesBySlot(36, upd, 16));
                if (whVt)
                {
                    img.ReadPtrRva(whVt + 17 * 8, &whOpen);
                    img.ReadPtrRva(whVt + 20 * 8, &whClose);
                    if (!whOpen && openHits.size() == 1) whOpen = openHits[0];
                    uint8_t updBuf[0x100] = {}, openBuf[0x100] = {}, baseBuf[0x400] = {};
                    if (whOpen && img.ReadBytes(upd, updBuf, sizeof updBuf) && img.ReadBytes(whOpen, openBuf, sizeof openBuf))
                    {
                        std::vector<uint64_t> callees;
                        FindBaseOpenCalls(openBuf, sizeof openBuf, whOpen, &callees);
                        for (uint64_t c : callees)
                        {
                            if (!img.ReadBytes(c, baseBuf, sizeof baseBuf)) continue;
                            if (ExtractWarehouse2Offsets(updBuf, sizeof updBuf, openBuf, sizeof openBuf,
                                                         baseBuf, sizeof baseBuf, &off))
                                break;
                        }
                    }
                }
            }
            char d[192] = {};
            if (whVt && whDtor && off.valid)
            {
                snprintf(d, sizeof d, "vt=+0x%llX inv=0x%X req=0x%X init=0x%X act=0x%X mode=0x%X dst=0x%X",
                         (unsigned long long)whVt, off.invKey, off.reqInvKey, off.init3FE,
                         off.active401, off.mode409, off.dstContainerKey);
                printRow("Warehouse2 (kOff_Wh2_*)", "OK", d);
            }
            else
            {
                snprintf(d, sizeof d, "updHits=%zu vt=+0x%llX open=+0x%llX offValid=%d",
                         updHits.size(), (unsigned long long)whVt, (unsigned long long)whOpen, off.valid ? 1 : 0);
                printRow("Warehouse2 (kOff_Wh2_*)", "FAIL", d);
            }
        }

        // 4. BucketMoveRule stride
        {
            const auto mbHits = img.FindPatternInExec(sig::kSig_ClientMoveBucketItem, 4);
            unsigned stride = 0;
            if (mbHits.size() == 1)
            {
                uint8_t mbBuf[0x300] = {};
                if (img.ReadBytes(mbHits[0], mbBuf, sizeof mbBuf))
                    ExtractBucketMoveRuleStride(mbBuf, sizeof mbBuf, &stride);
            }
            char d[128] = {};
            if (stride)
            {
                snprintf(d, sizeof d, "fn=+0x%llX stride=0x%X", (unsigned long long)mbHits[0], stride);
                printRow("BucketMoveRule stride", "OK", d);
            }
            else
            {
                snprintf(d, sizeof d, "mbHits=%zu stride=0", mbHits.size());
                printRow("BucketMoveRule stride", "FAIL", d);
            }
        }

        // 5. IsPetLooting
        {
            const auto rtti = img.FindRttiVtables(sig::kRtti_CondPetLooting, 4);
            uint64_t fn = 0, slot = 0, stub = 0, str = 0;
            char d[160] = {};
            if (!rtti.empty())
            {
                snprintf(d, sizeof d, "RTTI vt=+0x%llX", (unsigned long long)rtti[0]);
                printRow("IsPetLooting", "OK", d);
            }
            else if (img.FindConditionByLabelInImage(sig::kLabel_PetLooting, &fn, &slot, &stub, &str))
            {
                snprintf(d, sizeof d, "str=+0x%llX stub=+0x%llX slot=+0x%llX fn=+0x%llX",
                         (unsigned long long)str, (unsigned long long)stub,
                         (unsigned long long)slot, (unsigned long long)fn);
                printRow("IsPetLooting", "FALLBACK", d);
            }
            else
            {
                printRow("IsPetLooting", "FAIL", "missing (RTTI and label stub)");
            }
        }

        // 6. HasInteraction + 7. interactioninfo global (slot - 5)
        {
            const auto rtti = img.FindRttiVtables(sig::kRtti_CondHasInteraction, 4);
            uint64_t fn = 0, slot = 0, stub = 0, str = 0;
            char d[160] = {};
            if (!rtti.empty())
            {
                snprintf(d, sizeof d, "RTTI vt=+0x%llX", (unsigned long long)rtti[0]);
                printRow("HasInteraction", "OK", d);
            }
            else if (img.FindConditionByLabelInImage(sig::kLabel_HasInteraction, &fn, &slot, &stub, &str))
            {
                snprintf(d, sizeof d, "str=+0x%llX stub=+0x%llX slot=+0x%llX fn=+0x%llX",
                         (unsigned long long)str, (unsigned long long)stub,
                         (unsigned long long)slot, (unsigned long long)fn);
                printRow("HasInteraction", "FALLBACK", d);
            }
            else
            {
                printRow("HasInteraction", "FAIL", "missing (RTTI and label stub)");
            }

            uint64_t ig = 0;
            if (slot && img.InteractionGlobalFromHasSlotInImage(slot, &ig))
            {
                snprintf(d, sizeof d, "global=+0x%llX (via slot-5)", (unsigned long long)ig);
                printRow("interactioninfo global", "FALLBACK", d);
            }
            else
            {
                printRow("interactioninfo global", "FAIL", slot ? "slot-5 pattern missing" : "no HasInteraction slot");
            }
        }

        // 7. characterinfo global & UserManager global (Bloco A)
        {
            int itemVotes = 0, chrVotes = 0;
            const uint64_t gimG  = img.FindTableGlobalByStringXrefInImage(sig::kStr_GimmickInfoTable, 0, nullptr);
            const uint64_t itemG = img.FindTableGlobalByStringXrefInImage(sig::kStr_ItemInfoTable, gimG, &itemVotes);
            const uint64_t chrG  = img.FindTableGlobalByStringXrefInImage(sig::kStr_CharacterInfoTable, itemG, &chrVotes);
            char d[160] = {};
            if (chrG)
            {
                snprintf(d, sizeof d, "global=+0x%llX (%d votes)", (unsigned long long)chrG, chrVotes);
                printRow("characterinfo global", "FALLBACK", d);
            }
            else
            {
                printRow("characterinfo global", "FAIL", "string xref unresolved");
            }

            uint64_t umG = 0, umSlot = 0, umHelper = 0;
            if (img.FindUserManagerGlobalInImage(&umG, &umSlot, &umHelper))
            {
                snprintf(d, sizeof d, "global=+0x%llX (slot=+0x%llX helper=+0x%llX)",
                         (unsigned long long)umG, (unsigned long long)umSlot, (unsigned long long)umHelper);
                printRow("UserManager global", "OK", d);
            }
            else
            {
                printRow("UserManager global", "FAIL", "HorseStable chain unresolved");
            }

            uint64_t knwG = 0, knwSlot4 = 0, knwSlot2 = 0;
            if (img.FindTableGlobalByVtableSlotInImage(sig::kStr_KnowledgeInfoTable, &knwG, &knwSlot4, &knwSlot2))
            {
                snprintf(d, sizeof d, "global=+0x%llX (slot4=+0x%llX slot2=+0x%llX)",
                         (unsigned long long)knwG, (unsigned long long)knwSlot4, (unsigned long long)knwSlot2);
                printRow("knowledgeInfo global", "OK", d);
            }
            else
            {
                printRow("knowledgeInfo global", "FAIL", "vtable slot4->slot2 chain unresolved");
            }

            BondsLiveLayout bl{};
            img.FindBondsLiveLayoutInImage(chrG, &bl);
            if (bl.friendlyValid && bl.maritalValid)
            {
                snprintf(d, sizeof d, "FriendlyMgr=+0x%X (map=+0x%X aff=+0x%X stride=0x%X exp=+0x%X row=+0x%X) FieldMgr=+0x%X (vec=+0x%X stride=0x%X row=+0x%X st=+0x%X)",
                         bl.friendlyMgrOff, bl.friendlyMapOff, bl.affinityVecOff, bl.friendlyEntryStride, bl.friendlyEntryExpOff, bl.friendlyEntryRowOff,
                         bl.fieldMgrOff, bl.maritalVecPtrOff, bl.maritalEntryStride, bl.maritalCharRowOff, bl.maritalStateOff);
                printRow("bonds-live layout", "OK", d);
            }
            else if (bl.friendlyValid || bl.maritalValid)
            {
                snprintf(d, sizeof d, "friendly=%s marital=%s",
                         bl.friendlyValid ? "ok" : "miss", bl.maritalValid ? "ok" : "miss");
                printRow("bonds-live layout", "FALLBACK", d);
            }
            else
            {
                printRow("bonds-live layout", "FAIL", "FriendlyManager/FieldManager anchors unresolved");
            }

            // Verify all 6 inventory-expansion hook signatures (2 base + 4 holder-level paths)
            {
                const auto s1 = img.FindPatternInExec(sig::kSig_ApplyInventoryExpand, 4);
                const auto s2 = img.FindPatternInExec(sig::kSig_SetInventoryExpand, 4);
                const auto s3 = img.FindPatternInExec(sig::kSig_ServerExpandInvItem, 4);
                const auto s4 = img.FindPatternInExec(sig::kSig_ServerApplyExpandMem, 4);
                const auto s5 = img.FindPatternInExec(sig::kSig_HolderExpandInv, 4);
                const auto s6 = img.FindPatternInExec(sig::kSig_HolderExpandSlotNoLock, 4);
                if (s1.size() == 1 && s2.size() == 1 && s3.size() == 1 &&
                    s4.size() == 1 && s5.size() == 1 && s6.size() == 1)
                {
                    snprintf(d, sizeof d,
                             "apply=+0x%llX set=+0x%llX expandItem=+0x%llX applyMem=+0x%llX holderExpand=+0x%llX slotNoLock=+0x%llX",
                             (unsigned long long)s1[0], (unsigned long long)s2[0], (unsigned long long)s3[0],
                             (unsigned long long)s4[0], (unsigned long long)s5[0], (unsigned long long)s6[0]);
                    printRow("expand hooks (6)", "OK", d);
                }
                else
                {
                    snprintf(d, sizeof d,
                             "hits: apply=%zu set=%zu expandItem=%zu applyMem=%zu holderExpand=%zu slotNoLock=%zu",
                             s1.size(), s2.size(), s3.size(), s4.size(), s5.size(), s6.size());
                    printRow("expand hooks (6)", "FAIL", d);
                }
            }

            // CheckInventoryMaxSlotCount [420] condition node signature (RTTI-free)
            {
                const auto hits = img.FindPatternInExec(sig::kSig_CheckInventoryMaxSlotCount, 4);
                if (hits.size() == 1)
                {
                    snprintf(d, sizeof d, "fn=+0x%llX", (unsigned long long)hits[0]);
                    printRow("CheckInvMaxSlotCount", "OK", d);
                }
                else
                {
                    snprintf(d, sizeof d, "hits=%zu", hits.size());
                    printRow("CheckInvMaxSlotCount", "FAIL", d);
                }
            }

            // VendorExpandPrecheck call site + GetActorBucketCap target chain (RTTI-free)
            {
                const auto capHits    = img.FindPatternInExec(sig::kSig_GetActorBucketCap, 4);
                const auto vendorHits = img.FindPatternInExec(sig::kSig_VendorExpandPrecheck, 4);
                bool chainOk = false;
                uint64_t resolvedTarget = 0;
                if (capHits.size() == 1 && vendorHits.size() == 1)
                {
                    uint8_t callBytes[5] = {};
                    if (img.ReadBytes(vendorHits[0] + 8, callBytes, sizeof callBytes) && callBytes[0] == 0xE8)
                    {
                        const int64_t t1 = static_cast<int64_t>(vendorHits[0] + 8 + 5) + ReadI32Le(callBytes + 1);
                        if (t1 > 0)
                        {
                            resolvedTarget = static_cast<uint64_t>(t1);
                            uint8_t jmpBytes[5] = {};
                            if (img.ReadBytes(resolvedTarget, jmpBytes, sizeof jmpBytes) && jmpBytes[0] == 0xE9)
                            {
                                const int64_t t2 = static_cast<int64_t>(resolvedTarget + 5) + ReadI32Le(jmpBytes + 1);
                                if (t2 > 0) resolvedTarget = static_cast<uint64_t>(t2);
                            }
                            chainOk = (resolvedTarget == capHits[0]);
                        }
                    }
                }
                if (chainOk)
                {
                    snprintf(d, sizeof d, "ret=+0x%llX capFn=+0x%llX",
                             (unsigned long long)(vendorHits[0] + 0x0D),
                             (unsigned long long)capHits[0]);
                    printRow("VendorExpandPrecheck", "OK", d);
                }
                else
                {
                    snprintf(d, sizeof d, "hits: cap=%zu vendor=%zu target=+0x%llX",
                             capHits.size(), vendorHits.size(), (unsigned long long)resolvedTarget);
                    printRow("VendorExpandPrecheck", "FAIL", d);
                }
            }
        }

        printf("PROBE %s (%d fail)\n", fails == 0 ? "OK" : "FAILED", fails);
        return fails == 0 ? 0 : 1;
    }

    // --------------------------------------------------- [compat] summary log --
    namespace
    {
        struct CompatEntry
        {
            const char* name  = nullptr;
            CompatState state = CompatState::Unknown;
            char        detail[160] = {};
        };

        std::mutex g_compatMu;
        CompatEntry g_compatEntries[16] = {};
        int g_compatCount = 0;

        const char* StateStr(CompatState st)
        {
            switch (st)
            {
                case CompatState::Ok:       return "OK";
                case CompatState::Fallback: return "FALLBACK";
                case CompatState::Fail:     return "FAIL";
                default:                    return "UNKNOWN";
            }
        }
    }

    void ResetCompatStatus()
    {
        std::lock_guard<std::mutex> lk(g_compatMu);
        g_compatCount = 0;
        for (auto& e : g_compatEntries) e = {};
    }

    void SetCompatStatus(const char* name, CompatState st, const char* detail)
    {
        if (!name || !name[0]) return;
        std::lock_guard<std::mutex> lk(g_compatMu);
        for (int i = 0; i < g_compatCount; ++i)
        {
            if (g_compatEntries[i].name && strcmp(g_compatEntries[i].name, name) == 0)
            {
                g_compatEntries[i].state = st;
                strncpy_s(g_compatEntries[i].detail, detail ? detail : "", _TRUNCATE);
                return;
            }
        }
        if (g_compatCount < static_cast<int>(sizeof g_compatEntries / sizeof g_compatEntries[0]))
        {
            CompatEntry& e = g_compatEntries[g_compatCount++];
            e.name  = name;
            e.state = st;
            strncpy_s(e.detail, detail ? detail : "", _TRUNCATE);
        }
    }

    void LogCompatSummary()
    {
        std::lock_guard<std::mutex> lk(g_compatMu);
        if (g_compatCount == 0) return;
        char buf[1536] = {};
        int w = snprintf(buf, sizeof buf, "[compat]");
        for (int i = 0; i < g_compatCount && w + 12 < static_cast<int>(sizeof buf); ++i)
        {
            const auto& e = g_compatEntries[i];
            if (e.detail[0])
                w += snprintf(buf + w, sizeof buf - w, " | %s=%s(%s)", e.name, StateStr(e.state), e.detail);
            else
                w += snprintf(buf + w, sizeof buf - w, " | %s=%s", e.name, StateStr(e.state));
        }
        LOG("%s", buf);
    }
}
