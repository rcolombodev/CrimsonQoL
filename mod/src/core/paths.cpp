#include "paths.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace ml::Paths
{
    static std::wstring g_dir;
    static HMODULE      g_module = nullptr;

    static std::mutex        g_dataDirMu;
    static std::wstring      g_dataDir;
    static std::atomic<bool> g_dataDirReady{ false };

    static std::mutex   g_profileMu;
    static std::string  g_activeProfile = "Default";

    static const wchar_t* const kProfileCollectionFiles[] = {
        L"CrimsonQoL.checklist.tsv",
        L"CrimsonQoL.pins.tsv",
        L"CrimsonQoL.opened_chests.tsv",
        L"CrimsonQoL.goals.tsv",
        L"CrimsonQoL.routes.tsv",
        L"CrimsonQoL.bonds.tsv",
    };

    static std::string WideToUtf8(const std::wstring& w)
    {
        if (w.empty()) return std::string();
        const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
        std::string s(n > 0 ? n - 1 : 0, '\0');
        if (n > 1)
            WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, s.data(), n, nullptr, nullptr);
        return s;
    }

    static std::wstring Utf8ToWide(const std::string& s)
    {
        if (s.empty()) return std::wstring();
        const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
        std::wstring w(n > 0 ? n - 1 : 0, L'\0');
        if (n > 1)
            MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
        return w;
    }

    static bool IsReservedDosDeviceName(const std::string& name)
    {
        const size_t dot = name.find('.');
        const std::string stem = (dot == std::string::npos) ? name : name.substr(0, dot);
        if (_stricmp(stem.c_str(), "CON") == 0 ||
            _stricmp(stem.c_str(), "PRN") == 0 ||
            _stricmp(stem.c_str(), "AUX") == 0 ||
            _stricmp(stem.c_str(), "NUL") == 0)
            return true;
        if (stem.size() == 4 &&
            (_strnicmp(stem.c_str(), "COM", 3) == 0 || _strnicmp(stem.c_str(), "LPT", 3) == 0) &&
            stem[3] >= '1' && stem[3] <= '9')
            return true;
        return false;
    }

    static std::wstring ComputeDataDir()
    {
        wchar_t buf[MAX_PATH] = {};
        const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
        if (!n || n >= MAX_PATH) return std::wstring();
        std::wstring d(buf);
        if (d.back() != L'\\') d += L'\\';
        d += L"CrimsonQoL\\";
        if (!CreateDirectoryW(d.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
            return std::wstring();
        return d;
    }

    void Init(HMODULE module)
    {
        g_module = module;
        wchar_t buf[MAX_PATH] = {};
        GetModuleFileNameW(module, buf, MAX_PATH);
        std::wstring p(buf);
        const size_t slash = p.find_last_of(L"\\/");
        g_dir = (slash == std::wstring::npos) ? L".\\" : p.substr(0, slash + 1);
    }

    const std::wstring& Dir() { return g_dir; }

    std::wstring File(const wchar_t* name) { return g_dir + name; }

    std::string FileUtf8(const wchar_t* name) { return WideToUtf8(File(name)); }

    HMODULE Module() { return g_module; }

    // The environment variable rather than SHGetKnownFolderPath, which would
    // add ole32 to an import list the README spells out in full. Wine and
    // Proton set it in every prefix.
    const std::wstring& DataDir()
    {
        if (!g_dataDirReady.load(std::memory_order_acquire))
        {
            std::lock_guard<std::mutex> lk(g_dataDirMu);
            if (!g_dataDirReady.load(std::memory_order_relaxed))
            {
                g_dataDir = ComputeDataDir();
                g_dataDirReady.store(true, std::memory_order_release);
            }
        }
        return g_dataDir;
    }

    void RefreshDataDir()
    {
        std::lock_guard<std::mutex> lk(g_dataDirMu);
        g_dataDir = ComputeDataDir();
        g_dataDirReady.store(true, std::memory_order_release);
    }

    std::string DataDirUtf8() { return WideToUtf8(DataDir()); }

    bool ReadDataText(const wchar_t* fileName, const wchar_t* resourceName, std::string& out, bool* fromFile)
    {
        out.clear();
        if (fromFile) *fromFile = false;
        if (FILE* f = _wfopen(File(fileName).c_str(), L"rb"))
        {
            char buf[65536];
            size_t n;
            while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
            fclose(f);
            if (!out.empty()) { if (fromFile) *fromFile = true; return true; }
        }
        if (!g_module) return false;
        const HRSRC res = FindResourceW(g_module, resourceName, MAKEINTRESOURCEW(10) /* RT_RCDATA */);
        if (!res) return false;
        const HGLOBAL h = LoadResource(g_module, res);
        const void* p = h ? LockResource(h) : nullptr;
        const DWORD n = SizeofResource(g_module, res);
        if (!p || !n) return false;
        out.assign(static_cast<const char*>(p), n);
        return true;
    }

    std::string CleanProfileName(const char* raw)
    {
        if (!raw) return std::string();
        for (const unsigned char* p = reinterpret_cast<const unsigned char*>(raw); *p; ++p)
        {
            const unsigned char ch = *p;
            if (ch < 0x20u || ch == 0x7Fu) return std::string();
            if (ch == '/' || ch == '\\' || ch == '<' || ch == '>' ||
                ch == ':' || ch == '"'  || ch == '|' || ch == '?' || ch == '*')
                return std::string();
        }
        if (std::strstr(raw, "..") != nullptr) return std::string();

        std::string out(raw);
        while (!out.empty() && out.front() == ' ') out.erase(out.begin());
        while (!out.empty() && out.back() == ' ') out.pop_back();
        if (out.empty() || out.size() > 40) return std::string();
        if (out.front() == '.' || out.back() == '.') return std::string();
        if (IsReservedDosDeviceName(out)) return std::string();
        if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, out.c_str(), -1, nullptr, 0) <= 1)
            return std::string();
        if (_stricmp(out.c_str(), "Default") == 0)
            return "Default";
        return out;
    }

    bool IsDefaultProfileName(const char* raw)
    {
        if (!raw || !*raw) return true;
        const std::string clean = CleanProfileName(raw);
        return clean == "Default";
    }

    static std::wstring ProfilesRootDir()
    {
        const std::wstring& d = DataDir();
        return d.empty() ? (g_dir + L"CrimsonQoL.profiles") : (d + L"profiles");
    }

    static std::wstring ProfileDirForClean(const std::string& cleanName)
    {
        if (cleanName.empty() || cleanName == "Default")
        {
            const std::wstring& d = DataDir();
            return d.empty() ? g_dir : d;
        }
        return ProfilesRootDir() + L"\\" + Utf8ToWide(cleanName) + L"\\";
    }

    static std::wstring ProfileFolderNoSlashForClean(const std::string& cleanName)
    {
        return ProfilesRootDir() + L"\\" + Utf8ToWide(cleanName);
    }

    static bool IsExistingDirectory(const std::wstring& path)
    {
        const DWORD attrs = GetFileAttributesW(path.c_str());
        return attrs != INVALID_FILE_ATTRIBUTES &&
               (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0 &&
               (attrs & FILE_ATTRIBUTE_REPARSE_POINT) == 0;
    }

    static void DeleteProfileFolderContents(const std::wstring& folder)
    {
        WIN32_FIND_DATAW fd{};
        HANDLE h = FindFirstFileW((folder + L"\\*").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) return;
        do
        {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
                continue;
            const std::wstring item = folder + L"\\" + fd.cFileName;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_READONLY)
                SetFileAttributesW(item.c_str(), fd.dwFileAttributes & ~FILE_ATTRIBUTE_READONLY);
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                DeleteFileW(item.c_str());
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }

    std::string ActiveProfile()
    {
        std::lock_guard<std::mutex> lk(g_profileMu);
        return g_activeProfile.empty() ? std::string("Default") : g_activeProfile;
    }

    std::string SetActiveProfile(const char* name)
    {
        std::string clean = CleanProfileName(name);
        if (clean.empty()) clean = "Default";
        std::lock_guard<std::mutex> lk(g_profileMu);
        g_activeProfile = clean;
        return g_activeProfile;
    }

    std::wstring ProfileDir()
    {
        std::string active;
        {
            std::lock_guard<std::mutex> lk(g_profileMu);
            active = g_activeProfile.empty() ? std::string("Default") : g_activeProfile;
        }
        return ProfileDirForClean(active);
    }

    std::string ProfileDirUtf8() { return WideToUtf8(ProfileDir()); }

    std::wstring ProfileFile(const wchar_t* name)
    {
        return ProfileDir() + (name ? name : L"");
    }

    bool EnsureProfileDir()
    {
        std::string active;
        {
            std::lock_guard<std::mutex> lk(g_profileMu);
            active = g_activeProfile.empty() ? std::string("Default") : g_activeProfile;
        }
        if (active == "Default")
        {
            const std::wstring& d = DataDir();
            if (!d.empty())
                return CreateDirectoryW(d.c_str(), nullptr) != FALSE || GetLastError() == ERROR_ALREADY_EXISTS;
            return true;
        }
        const std::wstring root = ProfilesRootDir();
        if (!CreateDirectoryW(root.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
            return false;
        const std::wstring sub = ProfileFolderNoSlashForClean(active);
        if (!CreateDirectoryW(sub.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
            return false;
        return true;
    }

    std::vector<std::string> ListProfiles()
    {
        std::lock_guard<std::mutex> lk(g_profileMu);
        std::vector<std::string> out;
        out.push_back("Default");

        std::vector<std::string> sub;
        const std::wstring root = ProfilesRootDir();
        WIN32_FIND_DATAW fd{};
        HANDLE h = FindFirstFileW((root + L"\\*").c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE)
        {
            do
            {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
                if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
                const std::string utf8 = WideToUtf8(fd.cFileName);
                const std::string clean = CleanProfileName(utf8.c_str());
                if (clean.empty() || clean == "Default" || clean != utf8) continue;
                sub.push_back(clean);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }

        std::sort(sub.begin(), sub.end(), [](const std::string& a, const std::string& b) {
            const int cmp = _stricmp(a.c_str(), b.c_str());
            return cmp != 0 ? (cmp < 0) : (a < b);
        });
        out.insert(out.end(), sub.begin(), sub.end());
        return out;
    }

    bool ProfileExists(const char* name)
    {
        const std::string clean = CleanProfileName(name);
        if (clean.empty()) return false;
        if (clean == "Default") return true;
        std::lock_guard<std::mutex> lk(g_profileMu);
        return IsExistingDirectory(ProfileFolderNoSlashForClean(clean));
    }

    bool CreateProfile(const char* name)
    {
        const std::string clean = CleanProfileName(name);
        if (clean.empty() || clean == "Default") return false;
        std::lock_guard<std::mutex> lk(g_profileMu);
        const std::wstring root = ProfilesRootDir();
        const std::wstring sub  = ProfileFolderNoSlashForClean(clean);
        if (GetFileAttributesW(sub.c_str()) != INVALID_FILE_ATTRIBUTES) return false;
        if (!CreateDirectoryW(root.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
            return false;
        return CreateDirectoryW(sub.c_str(), nullptr) != FALSE;
    }

    bool RenameProfile(const char* oldName, const char* newName)
    {
        const std::string cleanOld = CleanProfileName(oldName);
        const std::string cleanNew = CleanProfileName(newName);
        if (cleanOld.empty() || cleanOld == "Default") return false;
        if (cleanNew.empty() || cleanNew == "Default") return false;
        std::lock_guard<std::mutex> lk(g_profileMu);
        const std::wstring oldFolder = ProfileFolderNoSlashForClean(cleanOld);
        const std::wstring newFolder = ProfileFolderNoSlashForClean(cleanNew);
        if (!IsExistingDirectory(oldFolder)) return false;
        if (GetFileAttributesW(newFolder.c_str()) != INVALID_FILE_ATTRIBUTES) return false;
        if (!MoveFileW(oldFolder.c_str(), newFolder.c_str())) return false;
        if (_stricmp(g_activeProfile.c_str(), cleanOld.c_str()) == 0)
            g_activeProfile = cleanNew;
        return true;
    }

    bool DuplicateProfile(const char* srcName, const char* dstName)
    {
        const std::string cleanSrc = CleanProfileName(srcName);
        const std::string cleanDst = CleanProfileName(dstName);
        if (cleanSrc.empty() || cleanDst.empty() || cleanDst == "Default") return false;
        std::lock_guard<std::mutex> lk(g_profileMu);
        if (cleanSrc != "Default" && !IsExistingDirectory(ProfileFolderNoSlashForClean(cleanSrc)))
            return false;
        const std::wstring root      = ProfilesRootDir();
        const std::wstring dstFolder = ProfileFolderNoSlashForClean(cleanDst);
        if (GetFileAttributesW(dstFolder.c_str()) != INVALID_FILE_ATTRIBUTES) return false;
        if (!CreateDirectoryW(root.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
            return false;
        if (!CreateDirectoryW(dstFolder.c_str(), nullptr))
            return false;

        const std::wstring srcDir = ProfileDirForClean(cleanSrc);
        const std::wstring dstDir = ProfileDirForClean(cleanDst);
        for (const wchar_t* file : kProfileCollectionFiles)
        {
            const std::wstring srcFile = srcDir + file;
            const DWORD attrs = GetFileAttributesW(srcFile.c_str());
            if (attrs == INVALID_FILE_ATTRIBUTES)
            {
                const DWORD err = GetLastError();
                if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND)
                    continue;
                DeleteProfileFolderContents(dstFolder);
                RemoveDirectoryW(dstFolder.c_str());
                return false;
            }
            if (attrs & FILE_ATTRIBUTE_DIRECTORY)
            {
                DeleteProfileFolderContents(dstFolder);
                RemoveDirectoryW(dstFolder.c_str());
                return false;
            }
            if (!CopyFileW(srcFile.c_str(), (dstDir + file).c_str(), TRUE))
            {
                DeleteProfileFolderContents(dstFolder);
                RemoveDirectoryW(dstFolder.c_str());
                return false;
            }
        }
        return true;
    }

    bool DeleteProfile(const char* name)
    {
        const std::string clean = CleanProfileName(name);
        if (clean.empty() || clean == "Default") return false;
        std::lock_guard<std::mutex> lk(g_profileMu);
        const std::wstring folder = ProfileFolderNoSlashForClean(clean);
        if (!IsExistingDirectory(folder)) return false;
        if (_stricmp(g_activeProfile.c_str(), clean.c_str()) == 0)
            g_activeProfile = "Default";
        DeleteProfileFolderContents(folder);
        return RemoveDirectoryW(folder.c_str()) != FALSE;
    }
}
