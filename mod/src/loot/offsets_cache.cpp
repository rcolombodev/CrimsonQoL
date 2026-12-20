#include "offsets_cache.h"

#include <Windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "../core/log.h"
#include "mem.h"

namespace ml::offsets_cache
{
    namespace
    {
        std::mutex g_mu;
        bool g_inited = false;
        bool g_valid = false;
        bool g_dirty = false;
        uint32_t g_timeDateStamp = 0;
        uint32_t g_sizeOfImage = 0;
        std::string g_shaShort;
        std::string g_exeId;
        std::wstring g_cachePath;
        std::unordered_map<std::string, uintptr_t> g_rvas;

        bool HashExeSample(const wchar_t* path, uint32_t timeDateStamp, uint32_t sizeOfImage, char outHex[17])
        {
            outHex[0] = '\0';
            HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                   nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h == INVALID_HANDLE_VALUE) return false;

            LARGE_INTEGER fsz{};
            if (!GetFileSizeEx(h, &fsz) || fsz.QuadPart <= 0)
            {
                CloseHandle(h);
                return false;
            }

            BCRYPT_ALG_HANDLE alg = nullptr;
            BCRYPT_HASH_HANDLE hh = nullptr;
            if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0)
            {
                CloseHandle(h);
                return false;
            }

            bool ok = false;
            if (BCryptCreateHash(alg, &hh, nullptr, 0, nullptr, 0, 0) == 0)
            {
                const uint64_t meta[2] = {
                    static_cast<uint64_t>(fsz.QuadPart),
                    (static_cast<uint64_t>(timeDateStamp) << 32) | sizeOfImage
                };
                ok = (BCryptHashData(hh, reinterpret_cast<PUCHAR>(const_cast<uint64_t*>(meta)),
                                     static_cast<ULONG>(sizeof(meta)), 0) == 0);

                // Hash deterministic 1 MiB samples at head, middle, and tail (~3 MiB total, ~2 ms).
                constexpr uint64_t kChunk = 1024u * 1024u;
                std::vector<uint8_t> buf(static_cast<size_t>(kChunk));
                const uint64_t fileSize = static_cast<uint64_t>(fsz.QuadPart);
                const uint64_t offsets[3] = {
                    0ull,
                    fileSize > kChunk * 2 ? (fileSize / 2 - kChunk / 2) : 0ull,
                    fileSize > kChunk ? (fileSize - kChunk) : 0ull
                };
                for (int i = 0; ok && i < 3; ++i)
                {
                    if (i == 1 && offsets[1] == offsets[0]) continue;
                    if (i == 2 && (offsets[2] == offsets[0] || offsets[2] == offsets[1])) continue;
                    LARGE_INTEGER li{};
                    li.QuadPart = static_cast<LONGLONG>(offsets[i]);
                    const DWORD toRead = static_cast<DWORD>(fileSize - offsets[i] < kChunk ? fileSize - offsets[i] : kChunk);
                    DWORD got = 0;
                    if (!SetFilePointerEx(h, li, nullptr, FILE_BEGIN) || !ReadFile(h, buf.data(), toRead, &got, nullptr) || !got)
                    {
                        ok = false;
                        break;
                    }
                    ok = (BCryptHashData(hh, buf.data(), got, 0) == 0);
                }

                uint8_t digest[32] = {};
                if (ok && BCryptFinishHash(hh, digest, sizeof(digest), 0) == 0)
                {
                    for (int i = 0; i < 8; ++i)
                        snprintf(outHex + i * 2, 3, "%02X", digest[i]);
                    outHex[16] = '\0';
                }
                else
                {
                    ok = false;
                }
                BCryptDestroyHash(hh);
            }
            BCryptCloseAlgorithmProvider(alg, 0);
            CloseHandle(h);
            return ok;
        }

        std::wstring BuildCachePath()
        {
            wchar_t localApp[MAX_PATH] = {};
            const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", localApp, MAX_PATH);
            if (!n || n >= MAX_PATH) return {};
            std::wstring dir = std::wstring(localApp) + L"\\CrimsonQoL";
            CreateDirectoryW(dir.c_str(), nullptr);
            return dir + L"\\offsets_cache.ini";
        }

        std::string Trim(const char* s)
        {
            while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') ++s;
            size_t len = strlen(s);
            while (len && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' || s[len - 1] == '\n')) --len;
            return std::string(s, len);
        }

        void LoadLocked()
        {
            g_rvas.clear();
            g_valid = false;
            g_dirty = false;
            if (g_cachePath.empty() || g_exeId.empty()) return;

            FILE* f = _wfopen(g_cachePath.c_str(), L"rb");
            if (!f)
            {
                g_dirty = true;
                return;
            }

            std::string section;
            std::string fileId;
            std::unordered_map<std::string, uintptr_t> parsed;
            char line[512] = {};
            while (fgets(line, sizeof(line), f))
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
                if (section == "exe" && k == "id")
                {
                    fileId = v;
                }
                else if (section == "rvas" && !k.empty() && !v.empty())
                {
                    char* end = nullptr;
                    const unsigned long long rva = _strtoui64(v.c_str(), &end, 0);
                    if (end && *end == '\0' && rva > 0 && rva < mem::Game().size)
                        parsed[k] = static_cast<uintptr_t>(rva);
                }
            }
            fclose(f);

            if (fileId == g_exeId)
            {
                g_rvas = std::move(parsed);
                g_valid = true;
                LOG("[cache] offsets_cache.ini matched %s (%zu RVAs)", g_exeId.c_str(), g_rvas.size());
            }
            else
            {
                g_dirty = true;
                LOG("[cache] offsets_cache.ini invalidated (cached '%s', exe '%s'); re-resolving",
                    fileId.empty() ? "none" : fileId.c_str(), g_exeId.c_str());
            }
        }
    }

    void Init()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_inited) return;
        g_inited = true;

        const mem::Module& m = mem::Game();
        if (!m.base) return;

        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(m.base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(m.base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE) return;

        g_timeDateStamp = nt->FileHeader.TimeDateStamp;
        g_sizeOfImage = nt->OptionalHeader.SizeOfImage;

        wchar_t exePath[MAX_PATH] = {};
        char shaHex[17] = "0000000000000000";
        if (GetModuleFileNameW(reinterpret_cast<HMODULE>(m.base), exePath, MAX_PATH))
            HashExeSample(exePath, g_timeDateStamp, g_sizeOfImage, shaHex);
        g_shaShort = shaHex;

        char idBuf[80] = {};
        snprintf(idBuf, sizeof(idBuf), "%08X_%08X_%s", g_timeDateStamp, g_sizeOfImage, g_shaShort.c_str());
        g_exeId = idBuf;

        g_cachePath = BuildCachePath();
        LoadLocked();
    }

    bool IsValid()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        return g_valid;
    }

    bool Get(const char* key, uintptr_t* outRva)
    {
        if (!key || !outRva) return false;
        std::lock_guard<std::mutex> lk(g_mu);
        if (!g_inited || !g_valid) return false;
        auto it = g_rvas.find(key);
        if (it == g_rvas.end() || !it->second || it->second >= mem::Game().size) return false;
        *outRva = it->second;
        return true;
    }

    void Set(const char* key, uintptr_t rva)
    {
        if (!key || !rva || rva >= mem::Game().size) return;
        std::lock_guard<std::mutex> lk(g_mu);
        if (!g_inited) return;
        auto it = g_rvas.find(key);
        if (it != g_rvas.end() && it->second == rva) return;
        g_rvas[key] = rva;
        g_dirty = true;
    }

    void Save()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (!g_inited || !g_dirty || g_cachePath.empty() || g_exeId.empty()) return;

        std::vector<std::pair<std::string, uintptr_t>> items(g_rvas.begin(), g_rvas.end());
        std::sort(items.begin(), items.end(), [](const auto& a, const auto& b) { return a.first < b.first; });

        std::wstring tmpPath = g_cachePath + L".tmp";
        FILE* f = _wfopen(tmpPath.c_str(), L"wb");
        if (!f) return;

        fprintf(f, "[exe]\n");
        fprintf(f, "id=%s\n", g_exeId.c_str());
        fprintf(f, "time_date_stamp=0x%08X\n", g_timeDateStamp);
        fprintf(f, "size_of_image=0x%08X\n", g_sizeOfImage);
        fprintf(f, "sha256_short=%s\n", g_shaShort.c_str());
        fprintf(f, "\n[rvas]\n");
        for (const auto& [k, v] : items)
            fprintf(f, "%s=0x%llX\n", k.c_str(), static_cast<unsigned long long>(v));
        fclose(f);

        if (MoveFileExW(tmpPath.c_str(), g_cachePath.c_str(), MOVEFILE_REPLACE_EXISTING))
        {
            g_valid = true;
            g_dirty = false;
            LOG("[cache] saved %zu RVAs to offsets_cache.ini (%s)", items.size(), g_exeId.c_str());
        }
        else
        {
            DeleteFileW(tmpPath.c_str());
        }
    }

    const std::string& ExeId()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        return g_exeId;
    }
}
