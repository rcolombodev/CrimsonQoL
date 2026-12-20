#pragma once
#include <cstdint>
#include <string>

// Versioned cache of validated RVAs in %LOCALAPPDATA%\CrimsonQoL\offsets_cache.ini,
// keyed by (TimeDateStamp, SizeOfImage, short SHA-256 of CrimsonDesert.exe).
// Automatically invalidated whenever the game executable changes.
namespace ml::offsets_cache
{
    void Init();
    bool IsValid();
    bool Get(const char* key, uintptr_t* outRva);
    void Set(const char* key, uintptr_t rva);
    void Save();
    const std::string& ExeId();
}
