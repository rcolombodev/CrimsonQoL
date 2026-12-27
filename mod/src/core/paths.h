#pragma once
#include <Windows.h>
#include <string>
#include <vector>

namespace ml::Paths
{
    void Init(HMODULE module);
    // Folder the .asi lives in, with a trailing backslash.
    const std::wstring& Dir();
    std::wstring File(const wchar_t* name);
    std::string  FileUtf8(const wchar_t* name);
    // %LOCALAPPDATA%\CrimsonQoL\ with a trailing backslash, created on first
    // use, or empty when Windows names no such folder. Backups, presets and a
    // copy of the ini live here, out of reach of a mod manager that clears
    // every file named after the plugin in bin64 when it reinstalls it.
    const std::wstring& DataDir();
    std::string DataDirUtf8();
    // Re-evaluates %LOCALAPPDATA% (used by unit tests when toggling LOCALAPPDATA).
    void RefreshDataDir();
    HMODULE Module();
    // A data table: the file next to the plugin when one exists (an override,
    // for trying a regenerated table), otherwise the copy compiled into the
    // plugin as an RCDATA resource. `fromFile` reports which one was read.
    bool ReadDataText(const wchar_t* fileName, const wchar_t* resourceName, std::string& out, bool* fromFile);

    // Named Playthrough Profiles:
    // - "Default" maps directly to root DataDir() (fallback Dir() when LOCALAPPDATA is unset).
    // - Named profiles map to DataDir()\profiles\<cleanName>\ (fallback Dir()\CrimsonQoL.profiles\<cleanName>\).
    std::string CleanProfileName(const char* raw);
    bool        IsDefaultProfileName(const char* raw);
    std::string ActiveProfile();
    std::string SetActiveProfile(const char* name);
    std::wstring ProfileDir();
    std::string  ProfileDirUtf8();
    std::wstring ProfileFile(const wchar_t* name);
    bool         EnsureProfileDir();
    std::vector<std::string> ListProfiles();
    bool ProfileExists(const char* name);
    bool CreateProfile(const char* name);
    bool RenameProfile(const char* oldName, const char* newName);
    bool DuplicateProfile(const char* srcName, const char* dstName);
    bool DeleteProfile(const char* name);
}
