#include "settings.h"

#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "log.h"
#include "paths.h"

namespace ml::Settings
{
    static Config       g_cfg;
    static std::wstring g_path;
    static bool         g_claimed   = false;
    static bool         g_dirty     = false;
    static ULONGLONG    g_dirtyAt   = 0;
    static ULONGLONG    g_lastCheck = 0;
    static ULONGLONG    g_knownTime = 0;
    // Set while reading a file that still carries the retired GatherStone
    // key with stone switched off. Read once by the version 4 migration.
    static bool g_sawGatherStoneOff = false;
    // Set while reading a file that already names LootDyes, so the version 8
    // migration leaves a value somebody wrote before first launch alone.
    static bool g_sawLootDyes = false;
    static bool g_sawFirstRunBannerDismissed = false;
    static int          g_generation = 0;
    static std::recursive_mutex g_mutex;

    Config& Get() { return g_cfg; }
    std::recursive_mutex& Mutex() { return g_mutex; }
    Config Snapshot() { std::lock_guard<std::recursive_mutex> lk(g_mutex); return g_cfg; }
    const std::wstring& Path() { if (g_path.empty()) g_path = Paths::File(L"CrimsonQoL.ini"); return g_path; }
    int Generation() { return g_generation; }

    static ULONGLONG FileTime()
    {
        WIN32_FILE_ATTRIBUTE_DATA fad = {};
        if (!GetFileAttributesExW(Path().c_str(), GetFileExInfoStandard, &fad)) return 0;
        ULARGE_INTEGER u; u.LowPart = fad.ftLastWriteTime.dwLowDateTime; u.HighPart = fad.ftLastWriteTime.dwHighDateTime;
        return u.QuadPart;
    }

    static std::string Trim(const std::string& s)
    {
        size_t a = 0, b = s.size();
        while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
        while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
        return s.substr(a, b - a);
    }

    static bool ReadFile(std::string& out)
    {
        FILE* f = _wfopen(Path().c_str(), L"rb");
        if (!f) return false;
        char buf[4096]; size_t n;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
        fclose(f);
        return true;
    }

    // A key code, or the default when the value is not one. With unbindable
    // set, a written 0 means the key is switched off instead: Ahplla on
    // Discord, 25 September 2026, plays on a controller, needed F10, F11 and
    // Home for other things, and every 0 typed into the ini came back as the
    // default. A written zero unbinds, and so does a key left empty: Tebren
    // on Discord, 1 October 2026, emptied every key to get Home back for
    // ReShade and the watch key came back as Home. A key missing from the
    // file never reaches here and keeps its default. A typo still falls
    // back. The menu key never unbinds, since the menu is how you rebind.
    //
    // Tebren said on 6 October 2026 that Home still opened the menu on
    // 1.6.47. The empty value above did unbind it, but anything else a person
    // types for "no key" (none, off, -1) and any key written by name (End, F12)
    // came back as the default with nothing in the log, so the ini and the
    // menu disagreed and the only sign was the key still working. Names are
    // read now, the usual words for no key unbind, and a value that is still
    // not a key says so at load, naming the key it fell back to.
    static int  Key(const char* name, const std::string& raw, int def, bool unbindable = false)
    {
        const std::string v = Trim(raw);
        // Issue #215: MenuKey=0 or an empty MenuKey used to read as Insert
        // without a word, so an ini tool that cleared the key showed None
        // while Insert still opened the menu. The keys list in the inimeta
        // keeps INI Master from writing it now; this says so if anything does.
        auto none = [&] {
            if (unbindable) return 0;
            char was[64];
            snprintf(was, sizeof was, "%s", KeyName(def));
            LOG("CrimsonQoL.ini: %s=%s asks for no key, and %s cannot be left unbound, so it stays %s.",
                name, v.c_str(), name, was);
            return def;
        };
        if (v.empty()) return none();
        if (v[0] >= '0' && v[0] <= '9')
        {
            // A number, decimal or 0x hex, with anything after it ignored the
            // way atoi always ignored it, so "36 ; Home" still reads as 36.
            const bool hex = v.size() > 2 && v[0] == '0' && (v[1] == 'x' || v[1] == 'X');
            const long i = strtol(v.c_str(), nullptr, hex ? 16 : 10);
            if (i == 0) return none();
            if (i > 0 && i < 256) return static_cast<int>(i);
        }
        else
        {
            static const char* kNone[] = { "none", "off", "no", "false", "unbound", "disabled", "not set", "-1" };
            // The menu key has no "no key": the menu is how you rebind.
            bool noKey = false;
            for (const char* w : kNone)
                if (_stricmp(v.c_str(), w) == 0) noKey = true;
            if (noKey) return none();
            // KeyName hands back one shared buffer, so each name is compared
            // before the next call writes over it.
            if (!noKey)
                for (int vk = 1; vk < 256; ++vk)
                    if (_stricmp(v.c_str(), KeyName(vk)) == 0) return vk;
        }
        char was[64];
        snprintf(was, sizeof was, "%s", KeyName(def));
        LOG("CrimsonQoL.ini: %s=%s is not a key this mod can read, so it stays %s. Write a key name such as End or F12, "
            "or a number%s.", name, v.c_str(), was, unbindable ? ", or leave it empty for no key" : "; this key cannot be left unbound");
        return def;
    }
    static float Range(const std::string& v, float lo, float hi, float def) { const float f = static_cast<float>(atof(v.c_str())); return (f >= lo && f <= hi) ? f : def; }
    static float OverlayCoord(const std::string& v)
    {
        char* end = nullptr;
        const float f = std::strtof(v.c_str(), &end);
        if (end == v.c_str() || !std::isfinite(f) || f < 0.0f) return -1.0f;
        return std::min(f, 32768.0f);
    }
    static int  Clamp(const std::string& v, int lo, int hi) { return std::clamp(atoi(v.c_str()), lo, hi); }
    static bool Flag(const std::string& v) { return atoi(v.c_str()) != 0; }

    static const char* DetectWindowsLanguage()
    {
        const LANGID langId = GetUserDefaultUILanguage();
        const WORD primary = PRIMARYLANGID(langId);
        const WORD sub = SUBLANGID(langId);
        switch (primary)
        {
            case LANG_PORTUGUESE:
                return (sub == SUBLANG_PORTUGUESE_BRAZILIAN) ? "pt-br" : "pt-pt";
            case LANG_SPANISH:
                return (sub == SUBLANG_SPANISH || sub == SUBLANG_SPANISH_MODERN) ? "es" : "es-419";
            case LANG_CHINESE:
                return (sub == SUBLANG_CHINESE_TRADITIONAL || sub == SUBLANG_CHINESE_HONGKONG || sub == SUBLANG_CHINESE_MACAU) ? "zh-tw" : "zh-cn";
            case LANG_BULGARIAN:  return "bg";
            case LANG_CZECH:      return "cs";
            case LANG_DANISH:     return "da";
            case LANG_GERMAN:     return "de";
            case LANG_GREEK:      return "el";
            case LANG_FINNISH:    return "fi";
            case LANG_FRENCH:     return "fr";
            case LANG_HUNGARIAN:  return "hu";
            case LANG_INDONESIAN: return "id";
            case LANG_ITALIAN:    return "it";
            case LANG_JAPANESE:   return "ja";
            case LANG_KOREAN:     return "ko";
            case LANG_NORWEGIAN:  return "nb";
            case LANG_DUTCH:      return "nl";
            case LANG_POLISH:     return "pl";
            case LANG_ROMANIAN:   return "ro";
            case LANG_RUSSIAN:    return "ru";
            case LANG_SWEDISH:    return "sv";
            case LANG_THAI:       return "th";
            case LANG_TURKISH:    return "tr";
            case LANG_UKRAINIAN:  return "uk";
            case LANG_VIETNAMESE: return "vi";
            default:              return "en";
        }
    }

    static void ApplyGeneral(Config& c, const std::string& k, const std::string& v)
    {
        if      (k == "Enabled")          c.enabled = Flag(v);
        else if (k == "MenuKey")          c.menuKey = Key("MenuKey", v, 0x28);
        else if (k == "ShowHud")          c.showHud = Flag(v);
        else if (k == "NotifyBagFull")    c.notifyBagFull = Flag(v);
        else if (k == "NotifyAutoStore")  c.notifyAutoStore = Flag(v);
        else if (k == "PetLootToStorage") c.petLootToStorage = Flag(v);
        else if (k == "WrapSwapChain")    c.wrapSwapChain = Flag(v);
        else if (k == "HookDX12")         c.hookDX12 = Flag(v);
        else if (k == "EnableDred")       c.enableDred = Flag(v);
        else if (k == "HookXInput")       c.hookXInput = Flag(v);
        else if (k == "OreBonus")         c.oreBonus = Clamp(v, 0, 10);
        else if (k == "BagMaxSlots")      { const int n = atoi(v.c_str()); c.bagMaxSlots = n <= 0 ? 0 : std::clamp(n, 240, 1460); }
        else if (k == "StorageMaxSlots")  { const int n = atoi(v.c_str()); c.storageMaxSlots = n <= 0 ? 0 : std::clamp(n, 100, 1460); }
        else if (k == "Language")         c.language = v;
        else if (k == "PadMenu")          c.padMenu   = static_cast<unsigned>(strtoul(v.c_str(), nullptr, 0));
        else if (k == "PadToggle")        c.padToggle = static_cast<unsigned>(strtoul(v.c_str(), nullptr, 0));
        else if (k == "PadBurst")         c.padBurst  = static_cast<unsigned>(strtoul(v.c_str(), nullptr, 0));
        else if (k == "PadWatch")         c.padWatch  = static_cast<unsigned>(strtoul(v.c_str(), nullptr, 0));
        else if (k == "KeyToggle")        c.keyToggle = Key("KeyToggle", v, 0x79, true);
        else if (k == "KeyBurst")         c.keyBurst = Key("KeyBurst", v, 0x7A, true);
        else if (k == "KeyWatch")         c.keyWatch = Key("KeyWatch", v, 0x22, true);
        else if (k == "KeyOwned")         c.keyOwned = Key("KeyOwned", v, 0, true);
        else if (k == "KeyMarkChest")     c.keyMarkChest = Key("KeyMarkChest", v, 0, true);
        else if (k == "PadOwned")         c.padOwned  = static_cast<unsigned>(strtoul(v.c_str(), nullptr, 0));
        else if (k == "ScansPerSec")      c.scansPerSec = Clamp(v, 1, 30);
        else if (k == "PerScan")          c.perScan = Clamp(v, 0, 64);
        else if (k == "BurstPerKey")      c.burstPerKey = Clamp(v, 0, 64);
        else if (k == "RetryAfterMs")     c.retryAfterMs = Clamp(v, 500, 60000);
        else if (k == "LootCorpses")      c.lootCorpses = Flag(v);
        else if (k == "SearchBodies")     c.searchBodies = Flag(v);
        else if (k == "PickUpItems")      c.pickUpItems = Flag(v);
        else if (k == "GatherPlants")     c.gatherPlants = Flag(v);
        else if (k == "GatherCrops")      c.gatherCrops = Flag(v);
        else if (k == "GatherCampFarm")   c.gatherCampFarm = Flag(v);
        else if (k == "PauseAtHome")      c.pauseAtHome = Flag(v);
        else if (k == "PauseWhenMounted") c.pauseMounted = Flag(v);
        else if (k == "GatherOre")        c.gatherOre = Flag(v);
        // Retired. Stone answers to Ore now, and a player who had this off
        // meant it, so the migration below turns that into the class rule
        // that says the same thing. Kept as a local so nothing else can
        // read it by accident.
        else if (k == "GatherStone")      g_sawGatherStoneOff = !Flag(v);
        else if (k == "GatherWood")       c.gatherWood = Flag(v);
        else if (k == "GatherUnknown")    c.gatherUnknown = Flag(v);
        else if (k == "CatchCreatures")   { c.catchInsects = Flag(v); c.catchAnimals = Flag(v); } // pre-0.3.4 key
        else if (k == "CatchInsects")     c.catchInsects = Flag(v);
        else if (k == "CatchFish")        c.catchFish = Flag(v);
        else if (k == "CatchAnimals")     c.catchAnimals = Flag(v);
        else if (k == "LootContainers")   c.lootContainers = Flag(v);
        else if (k == "LootFurniture")    c.lootFurniture = Flag(v);
        else if (k == "LootDyes")         { c.lootDyes = Flag(v); g_sawLootDyes = true; }
        else if (k == "ScanRange")        c.scanRange = Range(v, 5, 200, 40);
        else if (k == "LootRange")        c.lootRange = Range(v, 0, 200, 15);
        else if (k == "GatherRange")      c.gatherRange = Range(v, 0, 200, 6);
        else if (k == "CatchRange")       c.catchRange = Range(v, 0, 200, 8);
        else if (k == "CorpseRange")      c.corpseRange = Range(v, 0, 200, 8);
        else if (k == "MinRange")         c.minRange = Range(v, 0, 5, 0.35f);
        else if (k == "AutoArm")          c.autoArm = Flag(v);
        else if (k == "GatherVeins")      c.gatherVeins = Flag(v);
        else if (k == "BreakOre")         c.breakOre = Flag(v);
        else if (k == "DrawWells")        c.drawWells = Flag(v);
        else if (k == "ArmRange")         c.armRange = Range(v, 0, 60, 8);
        else if (k == "ArmContainers")    c.armContainers = Flag(v);
        else if (k == "LootOwned")        c.lootOwned = Flag(v);
        else if (k == "SkipQuestItems")   c.skipQuestItems = Flag(v);
        else if (k == "SkipNoSell")       c.skipNoSell = Flag(v);
        else if (k == "SkipQuestGear")    c.skipQuestGear = Flag(v);
        else if (k == "PetFilter")        c.petFilter = Flag(v);
        else if (k == "StopPetLooting")   c.stopPetLooting = Flag(v);
        else if (k == "StopPetBodies")    c.stopPetBodies = Flag(v);
        else if (k == "MinValueCopper")   c.minValueCopper = std::max(0, atoi(v.c_str()));
        else if (k == "MinFoodHealth")    c.minFoodHealth = std::max(0, atoi(v.c_str()));
        else if (k == "SkipCarriedGear")  c.skipCarriedGear = Flag(v);
        else if (k == "TakeUnknownItems") c.takeUnknownItems = Flag(v);
        else if (k == "DropRefused")      c.dropRefused = Flag(v);
        else if (k == "DropRefusedChests") c.dropRefusedChests = Flag(v);
        else if (k == "HideItemLog")      c.hideItemLog = Flag(v);
        else if (k == "SpareLivingCreatures") c.spareLiving = Flag(v);
        else if (k == "DebugLog")         c.debugLog = Flag(v);
        else if (k == "DeleteTestName")   c.deleteTestName = v;
        else if (k == "AutoSellMode")       c.autoSellMode = Clamp(v, 0, 3);
        else if (k == "AutoSellMaxTier")    c.autoSellMaxTier = Clamp(v, -1, 5);
        else if (k == "AutoSellTypes")      c.autoSellTypes = v;
        else if (k == "AutoSellDuplicates")  c.autoSellDuplicates = Flag(v);
        else if (k == "AutoSellKeepOneCopy") c.autoSellKeepOneCopy = Flag(v);
        else if (k == "AutoSellKeepOneStack") c.autoSellKeepOneStack = Flag(v);
        else if (k == "AutoSellKeepCount")   c.autoSellKeepCount = Clamp(v, 0, 9999);
        else if (k == "AutoSellMaxBatch")    c.autoSellMaxBatch = Clamp(v, 1, 1000);
        else if (k == "BreakTest")        c.breakTest = Clamp(v, 0, 2);
        else if (k == "EquipStrict")      c.equipStrict = Flag(v);
        else if (k == "DupeProbe")        c.dupeProbe = Flag(v);
        else if (k == "DescriptorDump")   c.descriptorDump = Flag(v);
        else if (k == "LogFolder")        c.logFolder = Flag(v);
        else if (k == "ActiveProfile")
        {
            const std::string clean = Paths::CleanProfileName(v.c_str());
            c.activeProfile = (clean == "Default") ? std::string() : clean;
        }
        else if (k == "PauseTracking")               c.pauseTracking = Flag(v);
        else if (k == "PauseOnSaveChange")           c.pauseOnSaveChange = Flag(v);
        else if (k == "FirstRunModeBannerDismissed") { c.firstRunModeBannerDismissed = Flag(v); g_sawFirstRunBannerDismissed = true; }
        else if (k == "MapFilterOverlayVisible")     c.mapFilterOverlayVisible = Flag(v);
        else if (k == "MapFilterOverlayCollapsed")   c.mapFilterOverlayCollapsed = Flag(v);
        else if (k == "MapFilterOverlayX")           c.mapFilterOverlayX = OverlayCoord(v);
        else if (k == "MapFilterOverlayY")           c.mapFilterOverlayY = OverlayCoord(v);
        else if (k == "AbyssBossRushMask")           c.abyssBossRushMask = static_cast<uint32_t>(strtoul(v.c_str(), nullptr, 0)) & 0x3FFu;
        else if (k == "ConfigVersion")    c.configVersion = atoi(v.c_str());
    }

    static bool WriteText(const std::wstring& path, const std::string& text);
    static std::string Serialize(const Config& c);
    static bool ReadWhole(const std::wstring& path, std::string& out);

    // Backups live as one dated file each in a backups folder. One is
    // written when the game starts with an ini that differs from the newest
    // backup, before this process can change anything, and the oldest are
    // dropped so the folder cannot grow forever.
    //
    // The folder, the presets and a copy of the ini moved out of bin64 into
    // %LOCALAPPDATA%\MasterLooter on 1 October 2026. Ahplla lost his ini, every
    // backup and every older log at once when DMM put 1.6.44 back over 1.6.45.
    // DMM's own changelog says it treats files sharing a plugin's name,
    // MasterLooter.ini for MasterLooter.asi, as part of that plugin, so all of
    // MasterLooter.* went with the swap and the next launch wrote defaults. The
    // backups were meant to be the way back from exactly that, and they sat in
    // the same blast radius. Where Windows names no such folder, they stay in
    // bin64 as before.
    static constexpr int kKeepBackups = 12;
    static std::wstring InData(const wchar_t* name, const wchar_t* fallback)
    {
        const std::wstring& d = Paths::DataDir();
        return d.empty() ? Paths::File(fallback) : d + name;
    }
    static std::wstring NormalizePath(const std::wstring& path)
    {
        if (path.empty()) return std::wstring();
        std::wstring full = path;
        wchar_t buf[MAX_PATH * 4] = {};
        const DWORD n = GetFullPathNameW(path.c_str(), static_cast<DWORD>(std::size(buf)), buf, nullptr);
        if (n > 0 && n < std::size(buf)) full.assign(buf, n);
        for (wchar_t& ch : full)
            if (ch == L'/') ch = L'\\';
        while (full.size() > 3 && full.back() == L'\\')
            full.pop_back();
        return full;
    }

    static bool SamePath(const std::wstring& a, const std::wstring& b)
    {
        const std::wstring na = NormalizePath(a);
        const std::wstring nb = NormalizePath(b);
        return !na.empty() && !nb.empty() && _wcsicmp(na.c_str(), nb.c_str()) == 0;
    }

    static std::wstring BackupDir() { return InData(L"backups", L"CrimsonQoL.backups"); }

    std::wstring ResolveCopyPath(const std::wstring& dataDir, const std::wstring& pluginDir)
    {
        if (dataDir.empty() || SamePath(dataDir, pluginDir)) return std::wstring();
        std::wstring d = dataDir;
        if (d.back() != L'\\' && d.back() != L'/') d += L'\\';
        const std::wstring candidate = d + L"CrimsonQoL.ini.backup";
        const std::wstring primary = pluginDir.empty() ? Path() : (pluginDir + ((pluginDir.back() == L'\\' || pluginDir.back() == L'/') ? L"CrimsonQoL.ini" : L"\\CrimsonQoL.ini"));
        return SamePath(candidate, primary) ? std::wstring() : candidate;
    }

    std::wstring CopyPath()
    {
        const std::wstring candidate = ResolveCopyPath(Paths::DataDir(), Paths::Dir());
        return (!candidate.empty() && !SamePath(candidate, Path())) ? candidate : std::wstring();
    }

    static std::wstring LegacyCopyPath()
    {
        const std::wstring& d = Paths::DataDir();
        if (d.empty() || SamePath(d, Paths::Dir())) return std::wstring();
        const std::wstring candidate = d + L"CrimsonQoL.ini";
        return SamePath(candidate, Path()) ? std::wstring() : candidate;
    }
    static const wchar_t* const kCollectionFiles[] = {
        L"CrimsonQoL.checklist.tsv", L"CrimsonQoL.pins.tsv",
        L"CrimsonQoL.opened_chests.tsv",
        L"CrimsonQoL.goals.tsv", L"CrimsonQoL.routes.tsv",
        L"CrimsonQoL.bonds.tsv"
    };
    static std::wstring CollectionRoot()
    {
        std::wstring d = Paths::ProfileDir();
        while (!d.empty() && (d.back() == L'\\' || d.back() == L'/'))
            d.pop_back();
        return d;
    }
    static std::wstring CollectionBackupPath(const std::string& stamp)
    {
        return BackupDir() + L"\\" + std::wstring(stamp.begin(), stamp.end()) + L".data";
    }
    static void RemoveCollectionFolder(const std::wstring& folder)
    {
        for (const wchar_t* name : kCollectionFiles) DeleteFileW((folder + L"\\" + name).c_str());
        DeleteFileW((folder + L"\\collection.complete").c_str());
        RemoveDirectoryW(folder.c_str());
    }
    static bool CopyCollectionFiles(const std::wstring& from, const std::wstring& to, bool authoritative)
    {
        if (!CreateDirectoryW(to.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return false;
        for (const wchar_t* name : kCollectionFiles)
        {
            const std::wstring src = from + L"\\" + name;
            const std::wstring dst = to + L"\\" + name;
            const DWORD attrs = GetFileAttributesW(src.c_str());
            if (attrs == INVALID_FILE_ATTRIBUTES)
            {
                const DWORD err = GetLastError();
                if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND)
                {
                    if (authoritative && !DeleteFileW(dst.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND) return false;
                    continue;
                }
                return false;
            }
            if (attrs & FILE_ATTRIBUTE_DIRECTORY) return false;
            if (!CopyFileW(src.c_str(), dst.c_str(), FALSE)) return false;
        }
        return true;
    }
    static bool WriteCollectionSnapshot(const std::string& stamp)
    {
        CreateDirectoryW(BackupDir().c_str(), nullptr);
        const std::wstring finalDir = CollectionBackupPath(stamp);
        const std::wstring tempDir = finalDir + L".tmp";
        RemoveCollectionFolder(tempDir);
        if (!CopyCollectionFiles(CollectionRoot(), tempDir, false)) { RemoveCollectionFolder(tempDir); return false; }
        if (!WriteText(tempDir + L"\\collection.complete", "CrimsonQoL collection backup v1\n"))
        { RemoveCollectionFolder(tempDir); return false; }
        RemoveCollectionFolder(finalDir);
        if (!MoveFileExW(tempDir.c_str(), finalDir.c_str(), MOVEFILE_WRITE_THROUGH))
        { RemoveCollectionFolder(tempDir); return false; }
        return true;
    }
    static bool CollectionSnapshotMatches(const std::string& stamp)
    {
        const std::wstring backup = CollectionBackupPath(stamp);
        if (GetFileAttributesW((backup + L"\\collection.complete").c_str()) == INVALID_FILE_ATTRIBUTES) return false;
        const std::wstring root = CollectionRoot();
        for (const wchar_t* name : kCollectionFiles)
        {
            const std::wstring a = root + L"\\" + name, b = backup + L"\\" + name;
            const DWORD aa = GetFileAttributesW(a.c_str()), ba = GetFileAttributesW(b.c_str());
            const bool ae = aa != INVALID_FILE_ATTRIBUTES && !(aa & FILE_ATTRIBUTE_DIRECTORY);
            const bool be = ba != INVALID_FILE_ATTRIBUTES && !(ba & FILE_ATTRIBUTE_DIRECTORY);
            if (ae != be) return false;
            if (!ae) continue;
            FILE* fa = _wfopen(a.c_str(), L"rb"); FILE* fb = _wfopen(b.c_str(), L"rb");
            if (!fa || !fb) { if (fa) fclose(fa); if (fb) fclose(fb); return false; }
            char xa[4096], xb[4096]; bool equal = true;
            for (;;)
            {
                const size_t na = fread(xa, 1, sizeof xa, fa), nb = fread(xb, 1, sizeof xb, fb);
                if (na != nb || (na && memcmp(xa, xb, na) != 0)) { equal = false; break; }
                if (!na) break;
            }
            fclose(fa); fclose(fb);
            if (!equal) return false;
        }
        return true;
    }
    static bool RestoreCollectionSnapshot(const std::string& stamp)
    {
        const std::wstring snapshot = CollectionBackupPath(stamp);
        if (GetFileAttributesW((snapshot + L"\\collection.complete").c_str()) == INVALID_FILE_ATTRIBUTES) return true;
        Paths::EnsureProfileDir();
        const std::wstring root = CollectionRoot();
        const std::wstring rollback = BackupDir() + L"\\restore-" + std::to_wstring(GetCurrentProcessId()) + L".tmp";
        RemoveCollectionFolder(rollback);
        if (!CopyCollectionFiles(root, rollback, false)) { RemoveCollectionFolder(rollback); return false; }
        if (!CopyCollectionFiles(snapshot, root, true))
        {
            const bool restored = CopyCollectionFiles(rollback, root, true);
            RemoveCollectionFolder(rollback);
            if (!restored) LOG_ERR("Collection restore failed and the previous files could not all be put back.");
            return false;
        }
        RemoveCollectionFolder(rollback);
        return true;
    }
    static bool g_fromCopy = false;
    static std::wstring g_copySource;
    bool RestoredFromCopy() { return g_fromCopy; }

    static bool ReadCopyFallback(std::string& out, std::wstring* outSource = nullptr)
    {
        auto tryPath = [&](const std::wstring& p) -> bool {
            if (p.empty()) return false;
            out.clear();
            if (ReadWhole(p, out) && out.find_first_not_of(" \t\r\n") != std::string::npos)
            {
                if (outSource) *outSource = p;
                return true;
            }
            out.clear();
            return false;
        };
        return tryPath(CopyPath()) || tryPath(LegacyCopyPath());
    }

    static void CleanupLegacyCopy()
    {
        const std::wstring legacy = LegacyCopyPath();
        if (legacy.empty() || SamePath(legacy, Path())) return;
        const DWORD attrs = GetFileAttributesW(legacy.c_str());
        if (attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY))
            DeleteFileW(legacy.c_str());
    }

    static bool WriteCopyMirror(const std::string& text)
    {
        const std::wstring copy = CopyPath();
        if (copy.empty() || SamePath(copy, Path())) return false;
        if (!WriteText(copy, text)) return false;
        CleanupLegacyCopy();
        return true;
    }

    // One key out of [CrimsonQoL] (falling back to legacy [MasterLooter] when
    // absent, with [CrimsonQoL] always winning), read the way ParseInto reads
    // it but without ApplyGeneral, whose complaints about a bad key would
    // otherwise be logged twice at every launch. An empty or missing ini falls
    // back to legacy MasterLooter.ini or the AppData recovery mirror exactly
    // as Load does.
    bool PeekLogFolder()
    {
        std::string text;
        bool present = ReadFile(text) && text.find_first_not_of(" \t\r\n") != std::string::npos;
        if (!present)
        {
            text.clear();
            present = ReadWhole(Paths::File(L"MasterLooter.ini"), text) &&
                      text.find_first_not_of(" \t\r\n") != std::string::npos;
        }
        if (!present)
        {
            text.clear();
            if (!ReadCopyFallback(text)) return false;
        }
        std::string section;
        bool hasCurrent = false, onCurrent = false, onLegacy = false;
        size_t pos = 0;
        while (pos < text.size())
        {
            size_t nl = text.find('\n', pos);
            if (nl == std::string::npos) nl = text.size();
            const std::string line = Trim(text.substr(pos, nl - pos));
            pos = nl + 1;
            if (line.empty() || line[0] == ';' || line[0] == '#') continue;
            if (line.front() == '[' && line.back() == ']') { section = line.substr(1, line.size() - 2); continue; }
            const bool isCurrent = (section == "CrimsonQoL");
            if (!isCurrent && section != "MasterLooter") continue;
            const size_t eq = line.find('=');
            if (eq == std::string::npos || Trim(line.substr(0, eq)) != "LogFolder") continue;
            const bool val = Flag(Trim(line.substr(eq + 1)));   // the last one wins, as in Load
            if (isCurrent) { onCurrent = val; hasCurrent = true; }
            else onLegacy = val;
        }
        return hasCurrent ? onCurrent : onLegacy;
    }
    // Bring the AppData recovery mirror in line with the ini in bin64, when
    // there is one and the two differ. Only the copy of the plugin that owns
    // the settings writes anything.
    static void RefreshCopy()
    {
        const std::wstring copy = CopyPath();
        if (!g_claimed || copy.empty()) return;
        std::string now, was;
        if (!ReadFile(now) || now.find_first_not_of(" \t\r\n") == std::string::npos) return;
        if (ReadWhole(copy, was) && was == now)
        {
            CleanupLegacyCopy();
            return;
        }
        WriteCopyMirror(now);
    }

    // "20260906-0850" on disk, "2026-09-06 08:50" on screen.
    static std::string StampNow(const char* suffix)
    {
        SYSTEMTIME lt{};
        GetLocalTime(&lt);
        char b[48];
        snprintf(b, sizeof b, "%04d%02d%02d-%02d%02d%s", lt.wYear, lt.wMonth, lt.wDay, lt.wHour, lt.wMinute, suffix ? suffix : "");
        return b;
    }

    std::string BackupLabel(const char* stamp)
    {
        const std::string s(stamp ? stamp : "");
        if (s.size() < 13 || s[8] != '-') return s;
        return s.substr(0, 4) + "-" + s.substr(4, 2) + "-" + s.substr(6, 2) + " " +
               s.substr(9, 2) + ":" + s.substr(11, 2) + s.substr(13);
    }

    static std::wstring BackupPath(const std::string& stamp)
    {
        std::wstring w(stamp.begin(), stamp.end());
        return BackupDir() + L"\\" + w + L".ini";
    }

    static bool BackupText(const std::string& stamp, const std::string& text)
    {
        if (text.empty()) return false;
        CreateDirectoryW(BackupDir().c_str(), nullptr);
        if (!WriteCollectionSnapshot(stamp)) return false;
        if (WriteText(BackupPath(stamp), text)) return true;
        RemoveCollectionFolder(CollectionBackupPath(stamp));
        return false;
    }

    // Newest first, so the list reads the way a person looks for one.
    int ListBackups(std::string* out, int max)
    {
        WIN32_FIND_DATAW fd;
        const std::wstring pat = BackupDir() + L"\\*.ini";
        HANDLE h = FindFirstFileW(pat.c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) return 0;
        std::vector<std::string> all;
        do
        {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::wstring w = fd.cFileName;
            if (w.size() > 4) w.resize(w.size() - 4);
            std::string name;
            for (wchar_t c : w) name += (c < 128) ? static_cast<char>(c) : '?';
            all.push_back(name);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        std::sort(all.begin(), all.end(), std::greater<std::string>());
        const int n = static_cast<int>(all.size()) < max ? static_cast<int>(all.size()) : max;
        for (int i = 0; i < n; ++i) out[i] = all[i];
        return n;
    }

    // The newest backup's name and text; false when there is none.
    static bool NewestBackup(std::string& name, std::string& text)
    {
        std::string names[1];
        if (ListBackups(names, 1) != 1) return false;
        name = names[0];
        return ReadWhole(BackupPath(name), text);
    }

    static void PruneBackups()
    {
        std::string names[256];
        const int n = ListBackups(names, 256);
        for (int i = kKeepBackups; i < n; ++i) DeleteBackup(names[i].c_str());
    }

    bool BackupExists(const char* stamp)
    {
        return GetFileAttributesW(BackupPath(stamp ? stamp : "").c_str()) != INVALID_FILE_ATTRIBUTES;
    }

    bool BackupHasCollection(const char* stamp)
    {
        if (!stamp || !*stamp) return false;
        return GetFileAttributesW((CollectionBackupPath(stamp) + L"\\collection.complete").c_str()) != INVALID_FILE_ATTRIBUTES;
    }

    std::string NextBackupStamp() { return StampNow(""); }

    bool BackupNow()
    {
        std::lock_guard<std::recursive_mutex> lk(g_mutex);
        const std::string stamp = StampNow("");
        if (!BackupText(stamp, Serialize(g_cfg))) return false;
        PruneBackups();
        LOG("Settings and collection backed up as %s.", BackupLabel(stamp.c_str()).c_str());
        return true;
    }

    static void ParseInto(const std::string& text, Config& c);
    int BackupRuleCount(const char* stamp)
    {
        std::string text;
        if (!stamp || !*stamp || !ReadWhole(BackupPath(stamp), text)) return -1;
        Config c;
        ParseInto(text, c);
        return static_cast<int>(c.classRule.size() + c.classFloor.size() + c.classMult.size() + c.tagRule.size() + c.itemRule.size());
    }

    bool DeleteBackup(const char* stamp)
    {
        if (!stamp || !*stamp) return false;
        if (!DeleteFileW(BackupPath(stamp).c_str())) return false;
        RemoveCollectionFolder(CollectionBackupPath(stamp));
        LOG("Backup %s deleted.", BackupLabel(stamp).c_str());
        return true;
    }

    // Reads an ini's text into `c`. Used for the live file, for a preset and
    // for a backup, so all three understand exactly the same format.
    // The highest value an item in the table has is 100,000 copper, so a floor
    // above that refuses the whole class and a larger number means nothing more.
    static constexpr int kMaxFloor = 100000;
    static constexpr int kMaxClassMult = 10;

    static void ParseInto(const std::string& text, Config& c)
    {
        std::string section;
        std::vector<std::pair<std::string, std::string>> legacyGeneral;
        std::vector<std::pair<std::string, std::string>> currentGeneral;
        size_t pos = 0;
        while (pos < text.size())
        {
            size_t nl = text.find('\n', pos);
            if (nl == std::string::npos) nl = text.size();
            std::string line = Trim(text.substr(pos, nl - pos));
            pos = nl + 1;
            if (line.empty() || line[0] == ';' || line[0] == '#') continue;
            if (line.front() == '[' && line.back() == ']') { section = line.substr(1, line.size() - 2); continue; }
            const size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            const std::string k = Trim(line.substr(0, eq));
            const std::string v = Trim(line.substr(eq + 1));
            if (k.empty()) continue;
            if (section == "CrimsonQoL") currentGeneral.emplace_back(k, v);
            else if (section == "MasterLooter") legacyGeneral.emplace_back(k, v);
            else if (section == "Classes") c.classRule[k] = atoi(v.c_str()) != 0 ? 1 : 0;
            else if (section == "ClassFloors") { const int f = atoi(v.c_str()); if (f > 0) c.classFloor[k] = std::min(f, kMaxFloor); }
            else if (section == "ClassMultipliers") { const int m = atoi(v.c_str()); if (m >= 2) c.classMult[k] = std::min(m, kMaxClassMult); }
            // Only =2 and up. Builds before 1.6.55 wrote =1 and started the
            // silence clock when the break was queued, so a slow game tick
            // could put a real vein here: LuxDragon's copper, 28 October 2026.
            // Each of those gets one more break and is learned again if it is
            // really silent.
            else if (section == "NotVeins") { if (atoi(v.c_str()) >= 2) c.notVeins.insert(k); }
            else if (section == "NodeYields") { if (!v.empty()) c.nodeYields[k] = v; }
            else if (section == "Tags") { const int r = atoi(v.c_str()); if (r == 1 || r == -1) c.tagRule[k] = r; }
            else if (section == "Items") { const int r = atoi(v.c_str()); const unsigned long key = strtoul(k.c_str(), nullptr, 10); if (key && (r == 1 || r == -1)) c.itemRule[static_cast<uint32_t>(key)] = r; }
        }
        // Apply legacy [MasterLooter] first so [CrimsonQoL] always takes
        // precedence regardless of section order in the file.
        for (const auto& kv : legacyGeneral) ApplyGeneral(c, kv.first, kv.second);
        for (const auto& kv : currentGeneral) ApplyGeneral(c, kv.first, kv.second);
    }

    // Ranges beyond the scan range can never trigger, so they are pulled in
    // wherever a config arrives from.
    static void Clamp(Config& c)
    {
        c.lootRange = std::min(c.lootRange, c.scanRange); c.gatherRange = std::min(c.gatherRange, c.scanRange);
        c.catchRange = std::min(c.catchRange, c.scanRange); c.corpseRange = std::min(c.corpseRange, c.scanRange);
        c.bagMaxSlots = c.bagMaxSlots <= 0 ? 0 : std::clamp(c.bagMaxSlots, 240, 1460);
        c.storageMaxSlots = c.storageMaxSlots <= 0 ? 0 : std::clamp(c.storageMaxSlots, 100, 1460);

        // micha31303, 31 October 2026: MenuKey set to Home, which KeyWatch
        // already was by default. Each press opened the menu and the watch key
        // put it straight into watch mode, the next press undid both, so the
        // menu never closed and never took a click, and reinstalling kept the
        // ini. A key that also opens the menu loses its other job here, so a
        // file already in that state comes back usable.
        struct { const char* name; int* vk; } other[] = {
            { "KeyToggle", &c.keyToggle }, { "KeyBurst", &c.keyBurst },
            { "KeyWatch", &c.keyWatch },   { "KeyOwned", &c.keyOwned },
            { "KeyMarkChest", &c.keyMarkChest },
        };
        for (auto& o : other)
            if (*o.vk && *o.vk == c.menuKey)
            {
                LOG("[settings] %s was the menu key too (%s), so it is unbound; bind it again under General, Keys",
                    o.name, KeyName(c.menuKey));
                *o.vk = 0;
            }
    }

    // Every correction a saved file needs, in version order.
    //
    // This lives in its own function because a preset is read by a second path
    // that used to skip the lot. A preset written before a migration carries
    // the settings that migration exists to correct, and loading one put them
    // straight back into the live config and wrote the old version number to
    // the ini with them. All three presets on this machine still say version 2,
    // which predates the recipe split, the stone switch going away and the five
    // class rules that were never classes. Whatever reads a file runs this.
    //
    // `text` is the file as it was read, kept for the version 2 backup.
    void ApplyModeToConfig(Config& c, AppMode mode)
    {
        if (mode == AppMode::Custom) return;
        if (mode == AppMode::TrackerOnly)
        {
            c.enabled          = false;
            c.keyToggle        = 0;
            c.keyBurst         = 0;
            c.bagMaxSlots      = 0;
            c.storageMaxSlots  = 0;
            c.oreBonus         = 0;
            c.petFilter        = false;
            c.stopPetLooting   = false;
            c.stopPetBodies    = false;
            c.petLootToStorage = false;
            c.hideItemLog      = false;
            c.autoArm          = false;
            c.armContainers    = false;
            c.gatherVeins      = false;
            c.breakOre         = false;
            c.showHud          = false;
            c.notifyBagFull    = false;
            c.notifyAutoStore  = false;
            return;
        }

        // TrackerAndLoot or Full
        c.enabled          = true;
        if (c.keyToggle == 0) c.keyToggle = 0x79; // VK_F10 (preserve custom non-zero bind)
        if (c.keyBurst  == 0) c.keyBurst  = 0x7A; // VK_F11 (preserve custom non-zero bind)
        c.bagMaxSlots      = (mode == AppMode::Full) ? 1460 : 0;
        c.storageMaxSlots  = (mode == AppMode::Full) ? 1460 : 0;
        c.showHud          = true;
        c.notifyBagFull    = true;
        c.notifyAutoStore  = true;
        c.autoArm          = true;
        c.armContainers    = true;
        c.gatherVeins      = true;
        c.breakOre         = true;
        if (!c.pickUpItems && !c.lootCorpses && !c.searchBodies &&
            !c.gatherPlants && !c.gatherCrops && !c.gatherOre && !c.gatherWood)
        {
            c.lootCorpses    = true;
            c.searchBodies   = true;
            c.pickUpItems    = true;
            c.gatherPlants   = true;
            c.gatherCrops    = true;
            c.gatherCampFarm = true;
            c.gatherOre      = true;
            c.gatherWood     = true;
            c.catchInsects   = true;
            c.catchFish      = true;
            c.catchAnimals   = true;
        }
        c.firstRunModeBannerDismissed = true;
    }

    AppMode DetectMode(const Config& c)
    {
        if (!c.enabled &&
            c.keyToggle == 0 &&
            c.keyBurst == 0 &&
            c.bagMaxSlots <= 0 &&
            c.storageMaxSlots <= 0 &&
            c.oreBonus == 0 &&
            !c.petFilter &&
            !c.stopPetLooting &&
            !c.stopPetBodies &&
            !c.petLootToStorage &&
            !c.hideItemLog)
        {
            return AppMode::TrackerOnly;
        }
        if (!c.enabled) return AppMode::Custom;
        if (c.keyToggle == 0 || c.keyBurst == 0) return AppMode::Custom;
        if (!c.autoArm || !c.gatherVeins || !c.breakOre) return AppMode::Custom;
        const bool anyCoreLoot = c.pickUpItems || c.lootCorpses || c.searchBodies ||
                                 c.gatherPlants || c.gatherCrops || c.gatherOre || c.gatherWood;
        if (!anyCoreLoot) return AppMode::Custom;
        if (c.bagMaxSlots <= 0 && c.storageMaxSlots <= 0)
            return AppMode::TrackerAndLoot;
        if (c.bagMaxSlots == 1460 && c.storageMaxSlots == 1460)
            return AppMode::Full;
        return AppMode::Custom;
    }

    AppMode DetectMode()
    {
        std::lock_guard<std::recursive_mutex> lk(g_mutex);
        return DetectMode(g_cfg);
    }

    void ApplyMode(AppMode mode)
    {
        if (mode == AppMode::Custom) return;
        {
            std::lock_guard<std::recursive_mutex> lk(g_mutex);
            ApplyModeToConfig(g_cfg, mode);
            ++g_generation;
        }
        Save();
    }

    static bool NearFloat(float a, float b)
    {
        return std::fabs(a - b) <= 0.05f;
    }

    void ApplyLootPresetToConfig(Config& c, LootPreset preset)
    {
        if (preset == LootPreset::Safe)
        {
            c.lootOwned = false; c.skipQuestItems = true; c.skipQuestGear = true;
            c.pickUpItems = true; c.lootCorpses = true; c.searchBodies = true;
            c.gatherPlants = true; c.gatherCrops = true; c.gatherOre = true; c.gatherWood = true;
            c.gatherUnknown = false; c.catchInsects = false; c.catchFish = false; c.catchAnimals = false;
            c.lootContainers = false; c.lootDyes = false; c.lootFurniture = false;
            c.gatherVeins = false; c.drawWells = false;
            c.scansPerSec = 5;
            c.scanRange = 40.0f; c.lootRange = 20.0f; c.gatherRange = 20.0f; c.catchRange = 15.0f; c.corpseRange = 25.0f;
        }
        else if (preset == LootPreset::Balanced)
        {
            c.lootOwned = false; c.skipQuestItems = true; c.skipQuestGear = true;
            c.pickUpItems = true; c.lootCorpses = true; c.searchBodies = true;
            c.gatherPlants = true; c.gatherCrops = true; c.gatherOre = true; c.gatherWood = true;
            c.gatherUnknown = false; c.catchInsects = true; c.catchFish = true; c.catchAnimals = true;
            c.lootContainers = false; c.lootDyes = false; c.lootFurniture = false;
            c.autoArm = true; c.gatherVeins = true; c.breakOre = true;
            c.scansPerSec = 5;
            c.scanRange = 80.0f; c.lootRange = 40.0f; c.gatherRange = 35.0f; c.catchRange = 25.0f; c.corpseRange = 40.0f;
        }
        else if (preset == LootPreset::FastFarm)
        {
            c.lootOwned = false; c.skipQuestItems = true; c.skipQuestGear = true;
            c.pickUpItems = true; c.lootCorpses = true; c.searchBodies = true;
            c.gatherPlants = true; c.gatherCrops = true; c.gatherOre = true; c.gatherWood = true;
            c.gatherUnknown = true; c.catchInsects = true; c.catchFish = true; c.catchAnimals = true;
            c.lootContainers = true; c.lootDyes = true; c.lootFurniture = false;
            c.autoArm = true; c.gatherVeins = true; c.breakOre = true;
            c.scansPerSec = 10;
            c.scanRange = 150.0f; c.lootRange = 75.0f; c.gatherRange = 65.0f; c.catchRange = 45.0f; c.corpseRange = 75.0f;
        }
    }

    LootPreset DetectLootPreset(const Config& c)
    {
        if (c.lootOwned || !c.skipQuestItems || !c.skipQuestGear ||
            !c.pickUpItems || !c.lootCorpses || !c.searchBodies ||
            !c.gatherPlants || !c.gatherCrops || !c.gatherOre || !c.gatherWood)
            return LootPreset::None;

        if (!c.gatherUnknown && !c.catchInsects && !c.catchFish && !c.catchAnimals &&
            !c.lootContainers && !c.lootDyes && !c.lootFurniture &&
            !c.gatherVeins && !c.drawWells &&
            NearFloat(c.scanRange, 40.0f) && NearFloat(c.lootRange, 20.0f) &&
            NearFloat(c.gatherRange, 20.0f) && NearFloat(c.catchRange, 15.0f) &&
            NearFloat(c.corpseRange, 25.0f))
            return LootPreset::Safe;

        if (!c.gatherUnknown && c.catchInsects && c.catchFish && c.catchAnimals &&
            !c.lootContainers && !c.lootDyes && !c.lootFurniture &&
            c.autoArm && c.gatherVeins && c.breakOre &&
            NearFloat(c.scanRange, 80.0f) && NearFloat(c.lootRange, 40.0f) &&
            NearFloat(c.gatherRange, 35.0f) && NearFloat(c.catchRange, 25.0f) &&
            NearFloat(c.corpseRange, 40.0f))
            return LootPreset::Balanced;

        if (c.gatherUnknown && c.catchInsects && c.catchFish && c.catchAnimals &&
            c.lootContainers && c.lootDyes && !c.lootFurniture &&
            c.autoArm && c.gatherVeins && c.breakOre &&
            NearFloat(c.scanRange, 150.0f) && NearFloat(c.lootRange, 75.0f) &&
            NearFloat(c.gatherRange, 65.0f) && NearFloat(c.catchRange, 45.0f) &&
            NearFloat(c.corpseRange, 75.0f))
            return LootPreset::FastFarm;

        return LootPreset::None;
    }

    void CaptureLootPresetSnapshot(LootPresetSnapshot& snap, const Config& c)
    {
        snap.valid          = true;
        snap.lootOwned      = c.lootOwned;
        snap.skipQuestItems = c.skipQuestItems;
        snap.skipQuestGear  = c.skipQuestGear;
        snap.pickUpItems    = c.pickUpItems;
        snap.lootCorpses    = c.lootCorpses;
        snap.searchBodies   = c.searchBodies;
        snap.gatherPlants   = c.gatherPlants;
        snap.gatherCrops    = c.gatherCrops;
        snap.gatherOre      = c.gatherOre;
        snap.gatherWood     = c.gatherWood;
        snap.gatherUnknown  = c.gatherUnknown;
        snap.catchInsects   = c.catchInsects;
        snap.catchFish      = c.catchFish;
        snap.catchAnimals   = c.catchAnimals;
        snap.lootContainers = c.lootContainers;
        snap.lootDyes       = c.lootDyes;
        snap.lootFurniture  = c.lootFurniture;
        snap.autoArm        = c.autoArm;
        snap.gatherVeins    = c.gatherVeins;
        snap.breakOre       = c.breakOre;
        snap.drawWells      = c.drawWells;
        snap.scanRange      = c.scanRange;
        snap.lootRange      = c.lootRange;
        snap.gatherRange    = c.gatherRange;
        snap.catchRange     = c.catchRange;
        snap.corpseRange    = c.corpseRange;
        snap.scansPerSec    = c.scansPerSec;
    }

    void RestoreLootPresetSnapshot(Config& c, LootPresetSnapshot& snap)
    {
        if (!snap.valid) return;
        c.lootOwned      = snap.lootOwned;
        c.skipQuestItems = snap.skipQuestItems;
        c.skipQuestGear  = snap.skipQuestGear;
        c.pickUpItems    = snap.pickUpItems;
        c.lootCorpses    = snap.lootCorpses;
        c.searchBodies   = snap.searchBodies;
        c.gatherPlants   = snap.gatherPlants;
        c.gatherCrops    = snap.gatherCrops;
        c.gatherOre      = snap.gatherOre;
        c.gatherWood     = snap.gatherWood;
        c.gatherUnknown  = snap.gatherUnknown;
        c.catchInsects   = snap.catchInsects;
        c.catchFish      = snap.catchFish;
        c.catchAnimals   = snap.catchAnimals;
        c.lootContainers = snap.lootContainers;
        c.lootDyes       = snap.lootDyes;
        c.lootFurniture  = snap.lootFurniture;
        c.autoArm        = snap.autoArm;
        c.gatherVeins    = snap.gatherVeins;
        c.breakOre       = snap.breakOre;
        c.drawWells      = snap.drawWells;
        c.scanRange      = snap.scanRange;
        c.lootRange      = snap.lootRange;
        c.gatherRange    = snap.gatherRange;
        c.catchRange     = snap.catchRange;
        c.corpseRange    = snap.corpseRange;
        c.scansPerSec    = snap.scansPerSec;
        snap.valid       = false;
    }

    void ClearLootPresetSnapshot(LootPresetSnapshot& snap)
    {
        snap.valid = false;
    }

    bool LootPresetFieldsDiffer(const Config& a, const Config& b)
    {
        return a.lootOwned      != b.lootOwned
            || a.skipQuestItems != b.skipQuestItems
            || a.skipQuestGear  != b.skipQuestGear
            || a.pickUpItems    != b.pickUpItems
            || a.lootCorpses    != b.lootCorpses
            || a.searchBodies   != b.searchBodies
            || a.gatherPlants   != b.gatherPlants
            || a.gatherCrops    != b.gatherCrops
            || a.gatherOre      != b.gatherOre
            || a.gatherWood     != b.gatherWood
            || a.gatherUnknown  != b.gatherUnknown
            || a.catchInsects   != b.catchInsects
            || a.catchFish      != b.catchFish
            || a.catchAnimals   != b.catchAnimals
            || a.lootContainers != b.lootContainers
            || a.lootDyes       != b.lootDyes
            || a.lootFurniture  != b.lootFurniture
            || a.autoArm        != b.autoArm
            || a.gatherVeins    != b.gatherVeins
            || a.breakOre       != b.breakOre
            || a.drawWells      != b.drawWells
            || !NearFloat(a.scanRange,   b.scanRange)
            || !NearFloat(a.lootRange,   b.lootRange)
            || !NearFloat(a.gatherRange, b.gatherRange)
            || !NearFloat(a.catchRange,  b.catchRange)
            || !NearFloat(a.corpseRange, b.corpseRange)
            || a.scansPerSec != b.scansPerSec;
    }

    LootPresetToggleResult ToggleLootPreset(Config& c, LootPresetSnapshot& snap, LootPreset clicked)
    {
        if (clicked == LootPreset::None)
            return LootPresetToggleResult::Unchanged;

        const LootPreset active = DetectLootPreset(c);
        if (clicked == active)
        {
            if (snap.valid)
            {
                RestoreLootPresetSnapshot(c, snap);
                return LootPresetToggleResult::Restored;
            }
            return LootPresetToggleResult::Unchanged;
        }

        // Preserve any original pre-preset snapshot when switching directly between active presets.
        if (active == LootPreset::None && !snap.valid)
            CaptureLootPresetSnapshot(snap, c);

        ApplyLootPresetToConfig(c, clicked);
        return LootPresetToggleResult::Applied;
    }

    bool ResetPaceToDefaults(Config& c)
    {
        const Config defaults{};
        const bool changed = (c.scansPerSec  != defaults.scansPerSec)
                          || (c.perScan      != defaults.perScan)
                          || (c.burstPerKey  != defaults.burstPerKey)
                          || (c.retryAfterMs != defaults.retryAfterMs);
        c.scansPerSec  = defaults.scansPerSec;
        c.perScan      = defaults.perScan;
        c.burstPerKey  = defaults.burstPerKey;
        c.retryAfterMs = defaults.retryAfterMs;
        return changed;
    }

    OverlayPos ClampMapFilterOverlayPos(float savedX, float savedY,
                                        float displayW, float displayH,
                                        float panelW, float panelH,
                                        float scale)
    {
        const float safeScale = (std::isfinite(scale) && scale > 0.1f) ? scale : 1.0f;
        const float safeW = (std::isfinite(displayW) && displayW > 1.0f) ? displayW : 1920.0f;
        const float safeH = (std::isfinite(displayH) && displayH > 1.0f) ? displayH : 1080.0f;
        const float safePanelW = (std::isfinite(panelW) && panelW > 1.0f) ? panelW : (218.0f * safeScale);
        const float safePanelH = (std::isfinite(panelH) && panelH > 1.0f) ? panelH : (32.0f * safeScale);
        const float margin = 8.0f;
        const float maxX = std::max(margin, safeW - safePanelW - margin);
        const float maxY = std::max(margin, safeH - safePanelH - margin);

        const bool hasSaved = std::isfinite(savedX) && std::isfinite(savedY) &&
                              savedX >= 0.0f && savedY >= 0.0f;
        const float rawX = hasSaved ? savedX : (safeW - (safePanelW + 16.0f * safeScale));
        const float rawY = hasSaved ? savedY : (142.0f * safeScale);

        OverlayPos out;
        out.x = std::clamp(rawX, margin, maxX);
        out.y = std::clamp(rawY, margin, maxY);
        return out;
    }

    static std::set<std::string> NormalizeAutoSellTypeTokens(const std::string& csv)
    {
        std::set<std::string> out;
        size_t pos = 0;
        while (pos < csv.size())
        {
            while (pos < csv.size() && (csv[pos] == ' ' || csv[pos] == ',' || csv[pos] == '\t')) ++pos;
            size_t end = pos;
            while (end < csv.size() && csv[end] != ',') ++end;
            size_t tend = end;
            while (tend > pos && (csv[tend - 1] == ' ' || csv[tend - 1] == '\t')) --tend;
            if (tend > pos)
            {
                std::string tok;
                tok.reserve(tend - pos);
                for (size_t i = pos; i < tend; ++i)
                    tok.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(csv[i]))));
                out.insert(std::move(tok));
            }
            pos = end + 1;
        }
        return out;
    }

    static constexpr const char* kAutoSellTypesSafe =
        "damaged-gear";
    static constexpr const char* kAutoSellTypesBalanced =
        "damaged-gear,weapon,shield,helm,body-armor,gloves,boots,cloak,accessory";
    static constexpr const char* kAutoSellTypesClearJunk =
        "damaged-gear,weapon,shield,helm,body-armor,gloves,boots,cloak,accessory,"
        "ring,necklace,earring,food,field-cooked,store-food,drink,trade-good,treasure";

    void ApplyAutoSellPresetToConfig(Config& c, AutoSellPreset preset)
    {
        if (preset == AutoSellPreset::Safe)
        {
            c.autoSellMaxTier      = 0;
            c.autoSellTypes        = kAutoSellTypesSafe;
            c.autoSellDuplicates   = false;
            c.autoSellKeepOneCopy  = true;
            c.autoSellKeepOneStack = true;
            c.autoSellKeepCount    = 10;
            c.autoSellMaxBatch     = 20;
        }
        else if (preset == AutoSellPreset::Balanced)
        {
            c.autoSellMaxTier      = 1;
            c.autoSellTypes        = kAutoSellTypesBalanced;
            c.autoSellDuplicates   = true;
            c.autoSellKeepOneCopy  = true;
            c.autoSellKeepOneStack = false;
            c.autoSellKeepCount    = 5;
            c.autoSellMaxBatch     = 40;
        }
        else if (preset == AutoSellPreset::ClearJunk)
        {
            c.autoSellMaxTier      = 2;
            c.autoSellTypes        = kAutoSellTypesClearJunk;
            c.autoSellDuplicates   = true;
            c.autoSellKeepOneCopy  = true;
            c.autoSellKeepOneStack = false;
            c.autoSellKeepCount    = 0;
            c.autoSellMaxBatch     = 100;
        }
    }

    AutoSellPreset DetectAutoSellPreset(const Config& c)
    {
        const std::set<std::string> toks = NormalizeAutoSellTypeTokens(c.autoSellTypes);
        auto matches = [&](int maxTier, const char* typesCsv, bool dup, bool keepOne,
                           bool keepStack, int keepCnt, int maxBatch) -> bool {
            return c.autoSellMaxTier == maxTier &&
                   c.autoSellDuplicates == dup &&
                   c.autoSellKeepOneCopy == keepOne &&
                   c.autoSellKeepOneStack == keepStack &&
                   c.autoSellKeepCount == keepCnt &&
                   c.autoSellMaxBatch == maxBatch &&
                   toks == NormalizeAutoSellTypeTokens(typesCsv);
        };
        if (matches(0, kAutoSellTypesSafe,      false, true, true,  10, 20))  return AutoSellPreset::Safe;
        if (matches(1, kAutoSellTypesBalanced,  true,  true, false,  5, 40))  return AutoSellPreset::Balanced;
        if (matches(2, kAutoSellTypesClearJunk, true,  true, false,  0, 100)) return AutoSellPreset::ClearJunk;
        return AutoSellPreset::Custom;
    }
    // `fromFile` is false only for a fresh config with nothing to correct.
    static bool Migrate(Config& c, const std::string& text, bool fromFile)
    {
        bool migrated = false;
        // Files written before version 2 carried a 20 m gather range the game
        // ignores and gathered unidentified nodes by default; bring both in line.
        if (fromFile && c.configVersion < 2)
        {
            BackupText(StampNow("-v1"), text);
            c.gatherRange = std::min(c.gatherRange, 6.0f);
            c.gatherUnknown = false;
            c.configVersion = 2;
            migrated = true;
            LOG("Settings migrated to version 2: gather range %.0f m, unidentified nodes off. The file as it was is kept as a backup.", c.gatherRange);
        }
        // Version 3 split the recipe class into one class per kind (cooking,
        // alchemy, furniture, Abyss gear, gear blueprints, skill books). A rule
        // written against "recipe" carries over to every kind, and one against
        // "recipe-book" to the skill books it used to cover, so nothing a
        // player switched off comes back on.
        if (fromFile && c.configVersion < 3)
        {
            static const char* kKinds[] = { "recipe-food", "recipe-potion", "recipe-furniture", "recipe-abyss-gear", "recipe-armor", "recipe-book", "skill-book",
                                            // 1.6.53 split this one off too. Version 9 moves a recipe rule to it, but
                                            // this step has already erased that rule by then.
                                            "recipe-vehicle" };
            const auto old = c.classRule.find("recipe");
            if (old != c.classRule.end())
            {
                const int v = old->second;
                for (const char* k : kKinds) if (!c.classRule.count(k)) c.classRule[k] = v;
                c.classRule.erase("recipe");
                LOG("Settings migrated to version 3: the recipe rule (%s) now covers each recipe kind.", v ? "loot" : "skip");
            }
            const auto book = c.classRule.find("recipe-book");
            if (book != c.classRule.end() && !c.classRule.count("skill-book")) c.classRule["skill-book"] = book->second;
            c.configVersion = 3;
            migrated = true;
        }
        // Stone lost its own switch: the game files most quarry stone under
        // mining, so Ore was already collecting it and the split only confused
        // people. Every rock answers to Ore now and which stones to keep is an
        // item rule. Someone who had turned Stone off wanted the stone left
        // behind, and turning Ore off instead would cost them the ore as well,
        // so the intent is carried across as a refusal of the class.
        if (fromFile && c.configVersion < 4)
        {
            if (g_sawGatherStoneOff && !c.classRule.count("stone"))
            {
                c.classRule["stone"] = 0;
                LOG("Settings migrated to version 4: stone has no switch of its own now, so the class stone is set to "
                    "skip, which is what turning that switch off used to mean.");
            }
            c.configVersion = 4;
            migrated = true;
        }
        // Five names in the class groups were not classes: metal is nothing,
        // and catalyst, goods, recipe and gimmick are tags. A rule saved under
        // one of them filtered nothing and the Loot all button could not clear
        // it, so the group it belonged to drew as a half-checked square for
        // good. Drop them and the squares go with them.
        if (fromFile && c.configVersion < 5)
        {
            int dropped = 0;
            for (const char* k : { "metal", "catalyst", "goods", "recipe", "gimmick" })
                dropped += static_cast<int>(c.classRule.erase(k));
            if (dropped)
                LOG("Settings migrated to version 5: dropped %d class rule(s) whose name is a tag or nothing at all; "
                    "they filtered nothing and left a group checkbox stuck half on.", dropped);
            c.configVersion = 5;
            migrated = true;
        }
        // 1.6.20 named a camp farm's 24 unlabelled crops and left them off,
        // on the grounds that a mod should not start harvesting somebody's farm
        // because a table row changed. LuxDragon pointed out on the posts tab
        // that this was only half a position: the other 17 camp-farm prefabs
        // carried tags of their own and were being collected the whole time, so
        // a fruit tree was harvested at one growth phase and skipped at the
        // next. Every phase of everything planted in a camp is one kind now and
        // the switch is on, which is the consistent half of what he asked for.
        //
        // The default alone reaches nobody: Save() writes GatherCampFarm on
        // every save, so a 1.6.20 file already says 0 whether its owner chose
        // that or not. Setting it here rather than clearing it means anyone who
        // had turned it on by hand stays on.
        if (fromFile && c.configVersion < 6)
        {
            if (!c.gatherCampFarm)
            {
                c.gatherCampFarm = true;
                LOG("Settings migrated to version 6: camp farm crops are collected, and every growth phase of one "
                    "now answers to that one switch instead of some of them answering to Plants and Wood. Turn "
                    "Camp farms off in the ini if you would rather harvest your own.");
            }
            c.configVersion = 6;
            migrated = true;
        }
        // Stop pets looting was one switch for loose items and bodies both.
        // It is two now, so someone who can live with a pet stripping corpses
        // can still keep it off loose junk, and the other way round. Whoever
        // had the one switch on had both halves on, so both stay on.
        if (fromFile && c.configVersion < 7)
        {
            if (c.stopPetLooting && !c.stopPetBodies)
            {
                c.stopPetBodies = true;
                LOG("Settings migrated to version 7: Stop pets looting is two switches now, loose items and bodies, "
                    "and both are on because the one switch was.");
            }
            c.configVersion = 7;
            migrated = true;
        }
        // Dyes left Furniture for a switch of their own. Until now a dye came
        // in exactly when Furniture was on, so the new switch starts where
        // Furniture stands and nobody's looting changes on the update. A file
        // that already names LootDyes keeps it: INI Master reads the key list
        // out of the new plugin, so it can be set before the first launch.
        if (fromFile && c.configVersion < 8)
        {
            if (!g_sawLootDyes)
            {
                c.lootDyes = c.lootFurniture;
                LOG("Settings migrated to version 8: dyes have their own switch now and it starts %s, as Furniture is.",
                    c.lootDyes ? "on" : "off");
            }
            c.configVersion = 8;
            migrated = true;
        }
        // 1.6.53 moved items out of three classes no group reached. Ship and
        // wagon parts left "equipment" for "vehicle-part", and the recipes
        // left "recipe" for "recipe-vehicle", "recipe-furniture" and
        // "recipe-armor". A rule on the old class carries to the new one
        // wherever that one has no rule of its own, so nothing a player
        // switched off by class comes back on.
        if (fromFile && c.configVersion < 9)
        {
            struct Move { const char* from; const char* to; };
            static const Move kMoves[] = {
                { "equipment", "vehicle-part" }, { "recipe", "recipe-vehicle" },
                { "recipe", "recipe-furniture" }, { "recipe", "recipe-armor" },
            };
            for (const Move& m : kMoves)
            {
                const auto old = c.classRule.find(m.from);
                if (old == c.classRule.end() || c.classRule.count(m.to)) continue;
                c.classRule[m.to] = old->second;
                LOG("Settings migrated to version 9: the %s rule (%s) now covers %s, where those items moved.",
                    m.from, old->second ? "loot" : "skip", m.to);
            }
            c.classRule.erase("equipment");
            c.classRule.erase("recipe");
            c.configVersion = 9;
            migrated = true;
        }
        if (fromFile && c.configVersion < 10)
        {
            if (!g_sawFirstRunBannerDismissed)
                c.firstRunModeBannerDismissed = true;
            c.configVersion = 10;
            migrated = true;
            LOG("Settings migrated to version 10: existing settings preserved.");
        }
        if (!fromFile)
        {
            ApplyModeToConfig(c, AppMode::TrackerOnly);
            c.firstRunModeBannerDismissed = false;
            c.configVersion = 10;
        }
        return migrated;
    }

    // Every change to the settings, one line each, measured against the last
    // text reported. Only the auto-loot switch used to write anything when it
    // changed, so a log could say what was set at launch and nothing after.
    // Fyreon87's ini of 24 September 2026 had 68 class rules where the log's
    // launch had 55 and Plants off where launch had it on, and when each
    // changed could only be pieced together from the first refusal it caused.
    // Diffing the serialized text catches the menu, the keys, a preset and a
    // backup alike, since all of them end in a save. The two sections the mod
    // fills in itself are left out; learning a yield or a non-vein already
    // logs its own line.
    static std::string g_reported;

    static std::vector<std::pair<std::string, std::string>> DiffLines(const std::string& text)
    {
        std::vector<std::pair<std::string, std::string>> out;
        std::string section;
        size_t at = 0;
        while (at < text.size())
        {
            size_t end = text.find('\n', at);
            if (end == std::string::npos) end = text.size();
            std::string line = text.substr(at, end - at);
            at = end + 1;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line[0] == ';') continue;
            if (line[0] == '[') { section = line.substr(1, line.find(']') - 1); continue; }
            if (section == "NotVeins" || section == "NodeYields") continue;
            const size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            const char* label = section == "Classes" ? "class " : section == "ClassFloors" ? "floor " : section == "ClassMultipliers" ? "multiplier " : section == "Tags" ? "tag " : section == "Items" ? "item " : "";
            out.emplace_back(label + line.substr(0, eq), line.substr(eq + 1));
        }
        std::sort(out.begin(), out.end());
        return out;
    }

    static void ReportChanges(const std::string& now, const char* how)
    {
        if (g_reported.empty() || now == g_reported) { g_reported = now; return; }
        const auto was = DiffLines(g_reported), is = DiffLines(now);
        g_reported = now;
        int n = 0, said = 0;
        size_t i = 0, j = 0;
        while (i < was.size() || j < is.size())
        {
            const char* key; const char* from; const char* to;
            if (j == is.size() || (i < was.size() && was[i].first < is[j].first))
            { key = was[i].first.c_str(); from = was[i].second.c_str(); to = "unset"; ++i; }
            else if (i == was.size() || is[j].first < was[i].first)
            { key = is[j].first.c_str(); from = "unset"; to = is[j].second.c_str(); ++j; }
            else
            {
                key = is[j].first.c_str(); from = was[i].second.c_str(); to = is[j].second.c_str(); ++i; ++j;
                if (!strcmp(from, to)) continue;
            }
            ++n;
            // A preset or a restored backup can change a hundred rules at once.
            if (said < 40) { ++said; LOG("[settings] %s %s -> %s%s", key, from, to, how); }
        }
        if (n > said) LOG("[settings] and %d more changes%s", n - said, how);
    }

    void Load()
    {
        Config c;
        c.configVersion = 1; // a file that predates the version key
        g_sawGatherStoneOff = false;   // this file speaks for itself, not the last one
        g_sawLootDyes = false;
        g_sawFirstRunBannerDismissed = false;
        bool migrated = false;
        std::string text;
        bool present = ReadFile(text);
        // A blank ini is one a writer has truncated and not refilled yet. Poll
        // already waits for it, but the Reload button and a launch both come
        // straight here, and loading it ran every migration as version 1 and
        // saved the defaults over the player's rules. A later load keeps what
        // it has and leaves the file time unknown, so the poll looks again; the
        // first load reads the AppData copy, as for a missing file.
        if (present && text.find_first_not_of(" \t\r\n") == std::string::npos)
        {
            if (g_generation > 0)
            {
                LOG("[settings] CrimsonQoL.ini is empty on disk, so the reload is skipped and the current settings stay.");
                return;
            }
            present = false;
        }
        // No ini in bin64: read the copy every save leaves in AppData, so a mod
        // manager that cleared the plugin's files costs nobody their settings.
        // Nothing is written here. Claim puts the file back, and only the copy
        // of the plugin that owns the settings ever calls Claim.
        g_fromCopy = false;
        g_copySource.clear();
        if (!present)
        {
            text.clear();
            if (ReadWhole(Paths::File(L"MasterLooter.ini"), text) &&
                text.find_first_not_of(" \t\r\n") != std::string::npos)
                present = true;
            else
            {
                text.clear();
                if (ReadCopyFallback(text, &g_copySource)) { present = true; g_fromCopy = true; }
                else text.clear();
            }
        }
        if (present) ParseInto(text, c);
        if (!present || (c.language.empty() && text.find("\nLanguage=") == std::string::npos && text.rfind("Language=", 0) != 0))
            c.language = DetectWindowsLanguage();
        migrated = Migrate(c, text, present);
        Clamp(c);
        g_cfg = c;
        g_knownTime = FileTime();
        // The migration used to set the dirty flag here and this line cleared it
        // three lines later, so version 2 was never written back. A v1 file was
        // migrated again on every launch: a hand-edited GatherUnknown=1 was
        // reverted every time rather than once, and each launch left another
        // "-v1" backup, so twelve slots of real backups were evicted in six
        // crash-and-relaunch cycles.
        g_dirty = migrated;
        if (migrated) g_dirtyAt = GetTickCount64();
        ++g_generation;
        // The first load sets the baseline; a later one is an edit on disk.
        ReportChanges(Serialize(c), " (the ini was edited on disk)");
        // An edit picked up while the game runs reaches the copy too. At the
        // launch's own load nothing is claimed yet, and Claim does it instead.
        if (!g_fromCopy) RefreshCopy();
        LOG("Settings %s: %d class rules, %d class floors, %d class multipliers, %d tag rules, %d item rules.",
            g_fromCopy ? "restored from the copy in AppData, because CrimsonQoL.ini was missing" : present ? "loaded" : "defaulted (no ini yet)",
            static_cast<int>(c.classRule.size()), static_cast<int>(c.classFloor.size()), static_cast<int>(c.classMult.size()), static_cast<int>(c.tagRule.size()), static_cast<int>(c.itemRule.size()));
        // Every range and switch that decides whether a thing is reached, written
        // down once. A report that something was taken "from further than I set"
        // could not be checked against a log before this: the log knew what the
        // mod did and never what it had been told to do.
        LOG("Settings ranges: scan %.1f loot %.1f gather %.1f catch %.1f corpse %.1f arm %.1f min %.2f.",
            c.scanRange, c.lootRange, c.gatherRange, c.catchRange, c.corpseRange, c.armRange, c.minRange);
        LOG("Settings switches: auto %d ground %d plants %d crops %d ore %d wood %d furniture %d dyes %d containers %d unknown %d "
            "corpses %d bodies %d veins %d arm %d owned %d quest %d nosell %d questgear %d pet %d stoppet %d stoppetbodies %d "
            "petstore %d minvalue %d minhealth %d carriedgear %d spareliving %d bagmax %d storagemax %d.",
            c.enabled, c.pickUpItems, c.gatherPlants, c.gatherCrops, c.gatherOre, c.gatherWood, c.lootFurniture,
            c.lootDyes, c.lootContainers, c.gatherUnknown, c.lootCorpses, c.searchBodies, c.gatherVeins, c.autoArm,
            c.lootOwned, c.skipQuestItems, c.skipNoSell, c.skipQuestGear, c.petFilter, c.stopPetLooting, c.stopPetBodies,
            c.petLootToStorage, c.minValueCopper, c.minFoodHealth, c.skipCarriedGear, c.spareLiving,
            c.bagMaxSlots, c.storageMaxSlots);
        // RevOGUwU, issue #82, 20 September 2026: two logs of a menu that
        // would not take a click, and neither could be read, because the
        // startup said which ranges and switches were set and never which key
        // opens the menu. A rebound MenuKey and a key the mod never sees look
        // identical without this. KeyName hands back one shared static buffer
        // for anything outside its switch, so each name is copied before the
        // next call overwrites it.
        char km[64], kw[64], kt[64], kb[64], ko[64];
        snprintf(km, sizeof km, "%s", KeyName(c.menuKey));
        snprintf(kw, sizeof kw, "%s", KeyName(c.keyWatch));
        snprintf(kt, sizeof kt, "%s", KeyName(c.keyToggle));
        snprintf(kb, sizeof kb, "%s", KeyName(c.keyBurst));
        snprintf(ko, sizeof ko, "%s", KeyName(c.keyOwned));
        LOG("Settings keys: menu %s, watch %s, on and off %s, loot once %s, take owned %s.%s",
            km, kw, kt, kb, ko, c.padMenu ? " A pad chord opens the menu as well." : "");
    }

    // The whole config as ini text: the live file, a preset and a backup are
    // all this same thing.
    static std::string Serialize(const Config& c)
    {
        std::string s;
        char b[512];
        s += "; CrimsonQoL settings. Edited live from the in-game menu (Insert by default);\n";
        s += "; hand edits are picked up within a second while the game runs.\n";
        s += "[CrimsonQoL]\n";
        snprintf(b, sizeof b, "Enabled=%d\nMenuKey=%d\nShowHud=%d\nNotifyBagFull=%d\nKeyToggle=%d\nKeyBurst=%d\nKeyWatch=%d\n",
                 c.enabled, c.menuKey, c.showHud, c.notifyBagFull, c.keyToggle, c.keyBurst, c.keyWatch); s += b;
        snprintf(b, sizeof b, "NotifyAutoStore=%d\nPetLootToStorage=%d\n", c.notifyAutoStore, c.petLootToStorage); s += b;
        snprintf(b, sizeof b, "WrapSwapChain=%d\n", c.wrapSwapChain); s += b;
        snprintf(b, sizeof b, "HookDX12=%d\n", c.hookDX12); s += b;
        snprintf(b, sizeof b, "EnableDred=%d\n", c.enableDred); s += b;
        snprintf(b, sizeof b, "HookXInput=%d\n", c.hookXInput); s += b;
        snprintf(b, sizeof b, "OreBonus=%d\n", c.oreBonus); s += b;
        snprintf(b, sizeof b, "BagMaxSlots=%d\nStorageMaxSlots=%d\n", c.bagMaxSlots, c.storageMaxSlots); s += b;
        snprintf(b, sizeof b, "Language=%s\n", c.language.c_str()); s += b;
        snprintf(b, sizeof b, "KeyOwned=%d\nPadOwned=%u\nKeyMarkChest=%d\n", c.keyOwned, c.padOwned, c.keyMarkChest); s += b;
        snprintf(b, sizeof b, "PadMenu=%u\nPadToggle=%u\nPadBurst=%u\nPadWatch=%u\n",
                 c.padMenu, c.padToggle, c.padBurst, c.padWatch); s += b;
        snprintf(b, sizeof b, "ScansPerSec=%d\nPerScan=%d\nBurstPerKey=%d\nRetryAfterMs=%d\n",
                 c.scansPerSec, c.perScan, c.burstPerKey, c.retryAfterMs); s += b;
        snprintf(b, sizeof b, "LootCorpses=%d\nSearchBodies=%d\nPickUpItems=%d\nGatherPlants=%d\nGatherCrops=%d\nGatherOre=%d\nGatherWood=%d\nGatherUnknown=%d\n",
                 c.lootCorpses, c.searchBodies, c.pickUpItems, c.gatherPlants, c.gatherCrops, c.gatherOre, c.gatherWood, c.gatherUnknown); s += b;
        snprintf(b, sizeof b, "GatherCampFarm=%d\n", c.gatherCampFarm); s += b;
        snprintf(b, sizeof b, "PauseAtHome=%d\n", c.pauseAtHome); s += b;
        snprintf(b, sizeof b, "PauseWhenMounted=%d\n", c.pauseMounted); s += b;
        snprintf(b, sizeof b, "CatchInsects=%d\nCatchFish=%d\nCatchAnimals=%d\nLootContainers=%d\nLootFurniture=%d\nLootDyes=%d\n",
                 c.catchInsects, c.catchFish, c.catchAnimals, c.lootContainers, c.lootFurniture, c.lootDyes); s += b;
        snprintf(b, sizeof b, "ScanRange=%.1f\nLootRange=%.1f\nGatherRange=%.1f\nCatchRange=%.1f\nCorpseRange=%.1f\nMinRange=%.2f\n",
                 c.scanRange, c.lootRange, c.gatherRange, c.catchRange, c.corpseRange, c.minRange); s += b;
        snprintf(b, sizeof b, "AutoArm=%d\nArmRange=%.1f\nArmContainers=%d\nGatherVeins=%d\n", c.autoArm, c.armRange, c.armContainers, c.gatherVeins); s += b;
        snprintf(b, sizeof b, "BreakOre=%d\nDrawWells=%d\n", c.breakOre, c.drawWells); s += b;
        snprintf(b, sizeof b, "LootOwned=%d\nSkipQuestItems=%d\nSkipNoSell=%d\nSkipQuestGear=%d\nMinValueCopper=%d\nTakeUnknownItems=%d\nPetFilter=%d\nStopPetLooting=%d\nStopPetBodies=%d\nDebugLog=%d\nConfigVersion=%d\n",
                 c.lootOwned, c.skipQuestItems, c.skipNoSell, c.skipQuestGear, c.minValueCopper, c.takeUnknownItems, c.petFilter, c.stopPetLooting, c.stopPetBodies, c.debugLog, c.configVersion); s += b;
        snprintf(b, sizeof b, "DropRefused=%d\nSpareLivingCreatures=%d\n", c.dropRefused, c.spareLiving); s += b;
        snprintf(b, sizeof b, "DropRefusedChests=%d\n", c.dropRefusedChests); s += b;
        snprintf(b, sizeof b, "HideItemLog=%d\n", c.hideItemLog); s += b;
        snprintf(b, sizeof b, "MinFoodHealth=%d\n", c.minFoodHealth); s += b;
        snprintf(b, sizeof b, "SkipCarriedGear=%d\n", c.skipCarriedGear); s += b;
        if (!c.deleteTestName.empty()) { snprintf(b, sizeof b, "DeleteTestName=%s\n", c.deleteTestName.c_str()); s += b; }
        snprintf(b, sizeof b, "AutoSellMode=%d\nAutoSellMaxTier=%d\nAutoSellTypes=%s\nAutoSellDuplicates=%d\nAutoSellKeepOneCopy=%d\nAutoSellKeepOneStack=%d\nAutoSellKeepCount=%d\nAutoSellMaxBatch=%d\n",
                 c.autoSellMode, c.autoSellMaxTier, c.autoSellTypes.c_str(), c.autoSellDuplicates, c.autoSellKeepOneCopy, c.autoSellKeepOneStack, c.autoSellKeepCount, c.autoSellMaxBatch); s += b;
        if (c.breakTest) { snprintf(b, sizeof b, "BreakTest=%d\n", c.breakTest); s += b; }
        if (c.equipStrict) { snprintf(b, sizeof b, "EquipStrict=1\n"); s += b; }
        if (c.dupeProbe)  { snprintf(b, sizeof b, "DupeProbe=1\n"); s += b; }
        if (c.descriptorDump) { snprintf(b, sizeof b, "DescriptorDump=1\n"); s += b; }
        snprintf(b, sizeof b, "LogFolder=%d\n", c.logFolder); s += b;
        snprintf(b, sizeof b, "ActiveProfile=%s\nPauseTracking=%d\nPauseOnSaveChange=%d\nFirstRunModeBannerDismissed=%d\n",
                 c.activeProfile.c_str(), c.pauseTracking, c.pauseOnSaveChange, c.firstRunModeBannerDismissed); s += b;
        snprintf(b, sizeof b, "MapFilterOverlayVisible=%d\nMapFilterOverlayCollapsed=%d\nMapFilterOverlayX=%.1f\nMapFilterOverlayY=%.1f\nAbyssBossRushMask=%u\n",
                 c.mapFilterOverlayVisible, c.mapFilterOverlayCollapsed,
                 (std::isfinite(c.mapFilterOverlayX) && c.mapFilterOverlayX >= 0.0f) ? c.mapFilterOverlayX : -1.0f,
                 (std::isfinite(c.mapFilterOverlayY) && c.mapFilterOverlayY >= 0.0f) ? c.mapFilterOverlayY : -1.0f,
                 c.abyssBossRushMask & 0x3FFu); s += b;
        s += "\n; class -> 1 loot, 0 skip (classes not listed are looted)\n[Classes]\n";
        for (const auto& kv : c.classRule) { s += kv.first; s += kv.second ? "=1\n" : "=0\n"; }
        s += "\n; class -> copper: items of that class worth less are skipped. Takes the place\n"
             "; of MinValueCopper for that class; a class not listed follows MinValueCopper.\n[ClassFloors]\n";
        for (const auto& kv : c.classFloor) if (kv.second > 0) { s += kv.first; s += '='; s += std::to_string(kv.second); s += '\n'; }
        s += "\n; class -> 2 to 10: what a gather node or ore vein this mod works drops of that\n"
             "; class comes out that many times over, through the game's own drop count. Items\n"
             "; on the ground, bodies and carcasses are never multiplied. A class not listed\n"
             "; drops what the game gives. Read at launch: setting the first one needs a restart.\n[ClassMultipliers]\n";
        for (const auto& kv : c.classMult) if (kv.second >= 2) { s += kv.first; s += '='; s += std::to_string(kv.second); s += '\n'; }
        s += "\n; tag -> 1 always loot, -1 never loot (wins over the class rule)\n[Tags]\n";
        for (const auto& kv : c.tagRule) { s += kv.first; s += kv.second > 0 ? "=1\n" : "=-1\n"; }
        s += "\n; item key -> 1 always loot, -1 never loot (wins over everything)\n[Items]\n";
        for (const auto& kv : c.itemRule) { snprintf(b, sizeof b, "%u=%d\n", kv.first, kv.second); s += b; }
        if (!c.notVeins.empty())
        {
            s += "\n; ore nodes that answered a break with nothing, so the mod gathers them\n"
                 "; instead. Worked out in play and written here so it is not worked out\n"
                 "; again every launch. Delete a line to let the mod try breaking it once more.\n"
                 "; Lines ending in =1 came from a build before 1.6.55, which could judge a real\n"
                 "; vein silent when the game was slow, and are tried once more.\n[NotVeins]\n";
            for (const std::string& n : c.notVeins) { s += n; s += "=2\n"; }
        }
        if (!c.nodeYields.empty())
        {
            s += "\n; what a gather node turned out to hold, learned from what fell out of it.\n"
                 "; The node table names a yield for 131 of its prefabs and the item rules can\n"
                 "; only reach a node that has one, so the rest are filled in here as they are\n"
                 "; met. Delete a line to have the mod work that one out again.\n[NodeYields]\n";
            for (const auto& kv : c.nodeYields) { s += kv.first; s += "="; s += kv.second; s += "\n"; }
        }
        return s;
    }

    static bool WriteText(const std::wstring& path, const std::string& text)
    {
        FILE* f = _wfopen(path.c_str(), L"wb");
        if (!f) { LOG_ERR("Could not write %ls", path.c_str()); return false; }
        fwrite(text.data(), 1, text.size(), f);
        fclose(f);
        return true;
    }

    void Save()
    {
        g_dirty = false;
        const std::string text = Serialize(g_cfg);
        ReportChanges(text, "");
        if (!g_claimed) return;
        if (WriteText(Path(), text)) g_knownTime = FileTime();
        WriteCopyMirror(text);
    }

    // --------------------------------------------------------- presets ----
    // A preset is the whole config written to MasterLooter.presets\<name>.ini,
    // so swapping between "everything" and "ore run" is two clicks, and so a
    // set of rules survives anything that happens to the live file.

    static std::wstring PresetDir() { return InData(L"presets", L"CrimsonQoL.presets"); }

    // Preset names become file names, so only what is safe in one is kept.
    std::string CleanPresetName(const char* raw)
    {
        std::string out;
        for (const char* p = raw ? raw : ""; *p && out.size() < 40; ++p)
        {
            const unsigned char ch = static_cast<unsigned char>(*p);
            if (isalnum(ch) || ch == ' ' || ch == '-' || ch == '_') out += static_cast<char>(ch);
        }
        while (!out.empty() && out.front() == ' ') out.erase(out.begin());
        while (!out.empty() && out.back() == ' ') out.pop_back();
        return out;
    }

    static std::wstring PresetPath(const std::string& name)
    {
        std::wstring w(name.begin(), name.end());
        return PresetDir() + L"\\" + w + L".ini";
    }

    int ListPresets(std::string* out, int max)
    {
        WIN32_FIND_DATAW fd;
        const std::wstring pat = PresetDir() + L"\\*.ini";
        HANDLE h = FindFirstFileW(pat.c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) return 0;
        int n = 0;
        do
        {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::wstring w = fd.cFileName;
            if (w.size() > 4) w.resize(w.size() - 4);   // drop .ini
            std::string name;
            for (wchar_t c : w) name += (c < 128) ? static_cast<char>(c) : '?';
            if (n < max) out[n++] = name;
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        std::sort(out, out + n);
        return n;
    }

    bool PresetExists(const char* rawName)
    {
        const std::string name = CleanPresetName(rawName);
        if (name.empty()) return false;
        return GetFileAttributesW(PresetPath(name).c_str()) != INVALID_FILE_ATTRIBUTES;
    }

    bool SavePreset(const char* rawName)
    {
        const std::string name = CleanPresetName(rawName);
        if (name.empty()) { LOG_ERR("A preset needs a name of letters, digits, spaces, dashes or underscores."); return false; }
        CreateDirectoryW(PresetDir().c_str(), nullptr);
        std::lock_guard<std::recursive_mutex> lk(g_mutex);
        if (!WriteText(PresetPath(name), Serialize(g_cfg))) return false;
        LOG("Preset \"%s\" saved.", name.c_str());
        return true;
    }

    // Everything a preset holds replaces what is loaded, rules included, and
    // the live file is rewritten from it so the swap survives a restart.
    bool LoadPreset(const char* rawName)
    {
        const std::string name = CleanPresetName(rawName);
        if (name.empty()) return false;
        std::string text;
        if (!ReadWhole(PresetPath(name), text)) { LOG_ERR("Preset \"%s\" could not be read.", name.c_str()); return false; }
        Config c;
        c.configVersion = 1;
        g_sawGatherStoneOff = false;
        g_sawLootDyes = false;
        g_sawFirstRunBannerDismissed = false;
        ParseInto(text, c);
        // A preset and a backup are saved files like any other and get the
        // same corrections. Without this, loading one written before a
        // migration put back exactly what that migration had taken out, and
        // wrote its old version number to the ini along with it.
        Migrate(c, text, true);
        Clamp(c);
        {
            std::lock_guard<std::recursive_mutex> lk(g_mutex);
            // What the mod worked out about the world survives a preset swap.
            // A preset is a set of preferences; which ore nodes refuse to break
            // is a fact about the game, and a preset saved before any of it was
            // learned would otherwise throw it away and make the player pay the
            // wasted breaks again.
            for (const std::string& n : g_cfg.notVeins) c.notVeins.insert(n);
            for (const auto& kv : g_cfg.nodeYields) c.nodeYields.insert(kv);
            c.activeProfile = g_cfg.activeProfile;
            c.pauseTracking = g_cfg.pauseTracking;
            c.pauseOnSaveChange = g_cfg.pauseOnSaveChange;
            g_cfg = c;
            ++g_generation;
        }
        MarkDirty();
        LOG("Preset \"%s\" loaded: %d class rules, %d class floors, %d class multipliers, %d tag rules, %d item rules.", name.c_str(),
            static_cast<int>(c.classRule.size()), static_cast<int>(c.classFloor.size()), static_cast<int>(c.classMult.size()), static_cast<int>(c.tagRule.size()), static_cast<int>(c.itemRule.size()));
        return true;
    }

    bool DeletePreset(const char* rawName)
    {
        const std::string name = CleanPresetName(rawName);
        if (name.empty()) return false;
        if (!DeleteFileW(PresetPath(name).c_str())) return false;
        LOG("Preset \"%s\" deleted.", name.c_str());
        return true;
    }

    // ---------------------------------------------------------- backup ----
    static bool ReadWhole(const std::wstring& path, std::string& out)
    {
        FILE* f = _wfopen(path.c_str(), L"rb");
        if (!f) return false;
        char buf[4096]; size_t got;
        while ((got = fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, got);
        fclose(f);
        return !out.empty();
    }

    static void PutU32(FILE* f, uint32_t v)
    {
        const unsigned char b[4] = { static_cast<unsigned char>(v), static_cast<unsigned char>(v >> 8),
                                     static_cast<unsigned char>(v >> 16), static_cast<unsigned char>(v >> 24) };
        fwrite(b, 1, sizeof b, f);
    }
    static void PutU64(FILE* f, uint64_t v)
    {
        PutU32(f, static_cast<uint32_t>(v)); PutU32(f, static_cast<uint32_t>(v >> 32));
    }
    static bool GetU32(const std::string& b, size_t& p, uint32_t& v)
    {
        if (p + 4 > b.size()) return false;
        v = static_cast<unsigned char>(b[p]) | (static_cast<uint32_t>(static_cast<unsigned char>(b[p + 1])) << 8) |
            (static_cast<uint32_t>(static_cast<unsigned char>(b[p + 2])) << 16) |
            (static_cast<uint32_t>(static_cast<unsigned char>(b[p + 3])) << 24);
        p += 4; return true;
    }
    static bool GetU64(const std::string& b, size_t& p, uint64_t& v)
    {
        uint32_t lo = 0, hi = 0;
        if (!GetU32(b, p, lo) || !GetU32(b, p, hi)) return false;
        v = static_cast<uint64_t>(lo) | (static_cast<uint64_t>(hi) << 32); return true;
    }

    bool ExportPortableBackup(const wchar_t* path)
    {
        if (!path || !*path) return false;
        std::lock_guard<std::recursive_mutex> lk(g_mutex);
        const std::string ini = Serialize(g_cfg);
        FILE* f = _wfopen(path, L"wb");
        if (!f) return false;
        const char magic[8] = { 'C','Q','O','L','B','K','1','\0' };
        bool ok = fwrite(magic, 1, sizeof magic, f) == sizeof magic;
        const uint32_t count = 1u + static_cast<uint32_t>(sizeof(kCollectionFiles) / sizeof(kCollectionFiles[0]));
        if (ok) PutU32(f, count);
        auto writeEntry = [&](const std::string& name, const std::string& data) {
            if (name.size() > 255 || data.size() > 64u * 1024u * 1024u) return false;
            const unsigned char n = static_cast<unsigned char>(name.size());
            if (fwrite(&n, 1, 1, f) != 1 || fwrite(name.data(), 1, name.size(), f) != name.size()) return false;
            PutU64(f, static_cast<uint64_t>(data.size()));
            return data.empty() || fwrite(data.data(), 1, data.size(), f) == data.size();
        };
        if (ok) ok = writeEntry("CrimsonQoL.ini", ini);
        const std::wstring root = CollectionRoot();
        for (const wchar_t* filename : kCollectionFiles)
        {
            if (!ok) break;
            std::string name; for (wchar_t c : std::wstring(filename)) name.push_back(c < 128 ? static_cast<char>(c) : '?');
            std::string data;
            ReadWhole(root + L"\\" + filename, data); // missing files are represented as empty entries
            ok = writeEntry(name, data);
        }
        if (fclose(f) != 0) ok = false;
        if (!ok) DeleteFileW(path);
        return ok;
    }

    bool ImportPortableBackup(const wchar_t* path)
    {
        if (!path || !*path) return false;
        std::string bundle;
        FILE* f = _wfopen(path, L"rb");
        if (!f) return false;
        if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return false; }
        const long length = ftell(f);
        if (length < 12 || length > 256L * 1024L * 1024L || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return false; }
        bundle.resize(static_cast<size_t>(length));
        const bool readOk = fread(bundle.data(), 1, bundle.size(), f) == bundle.size();
        fclose(f);
        if (!readOk || bundle.compare(0, 8, "CQOLBK1\0", 8) != 0) return false;
        size_t pos = 8; uint32_t count = 0;
        constexpr uint32_t kFullBundleEntries     = 1u + static_cast<uint32_t>(sizeof(kCollectionFiles) / sizeof(kCollectionFiles[0]));
        constexpr uint32_t kPreBondsBundleEntries = kFullBundleEntries - 1u; // v1.7.0 pre-bonds bundles without CrimsonQoL.bonds.tsv
        constexpr uint32_t kLegacyBundleEntries   = kFullBundleEntries - 2u; // pre-v1.7.0 bundles without opened_chests.tsv or bonds.tsv
        if (!GetU32(bundle, pos, count) ||
            (count != kFullBundleEntries && count != kPreBondsBundleEntries && count != kLegacyBundleEntries))
            return false;
        std::map<std::string, std::string> entries;
        uint64_t total = 0;
        for (uint32_t i = 0; i < count; ++i)
        {
            if (pos >= bundle.size()) return false;
            const uint8_t n = static_cast<uint8_t>(bundle[pos++]);
            if (!n || pos + n > bundle.size()) return false;
            std::string name = bundle.substr(pos, n); pos += n;
            uint64_t bytes = 0;
            if (!GetU64(bundle, pos, bytes) || bytes > 64u * 1024u * 1024u || bytes > bundle.size() - pos) return false;
            total += bytes; if (total > 256u * 1024u * 1024u) return false;
            const bool allowed = name == "CrimsonQoL.ini" ||
                std::any_of(std::begin(kCollectionFiles), std::end(kCollectionFiles), [&](const wchar_t* w) {
                    std::string expected; for (wchar_t c : std::wstring(w)) expected.push_back(c < 128 ? static_cast<char>(c) : '?');
                    return name == expected;
                });
            if (!allowed || entries.count(name)) return false;
            entries.emplace(std::move(name), bundle.substr(pos, static_cast<size_t>(bytes)));
            pos += static_cast<size_t>(bytes);
        }
        if (pos != bundle.size() || !entries.count("CrimsonQoL.ini") || entries["CrimsonQoL.ini"].empty()) return false;
        if (count == kLegacyBundleEntries &&
            (entries.count("CrimsonQoL.opened_chests.tsv") != 0 || entries.count("CrimsonQoL.bonds.tsv") != 0))
            return false;
        if (count == kPreBondsBundleEntries && entries.count("CrimsonQoL.bonds.tsv") != 0)
            return false;

        const std::string stamp = StampNow(("-portable-" + std::to_string(GetTickCount64())).c_str());
        CreateDirectoryW(BackupDir().c_str(), nullptr);
        const std::wstring stage = CollectionBackupPath(stamp) + L".tmp";
        RemoveCollectionFolder(stage);
        if (!CreateDirectoryW(stage.c_str(), nullptr)) return false;
        bool ok = WriteText(BackupPath(stamp), entries["CrimsonQoL.ini"]);
        for (const wchar_t* filename : kCollectionFiles)
        {
            if (!ok) break;
            std::string name; for (wchar_t c : std::wstring(filename)) name.push_back(c < 128 ? static_cast<char>(c) : '?');
            const auto it = entries.find(name);
            if (it == entries.end()) continue; // omitted in legacy 5-entry bundles -> cleared by authoritative restore
            ok = WriteText(stage + L"\\" + filename, it->second);
        }
        if (ok) ok = WriteText(stage + L"\\collection.complete", "CrimsonQoL collection backup v1\n");
        if (ok) ok = MoveFileExW(stage.c_str(), CollectionBackupPath(stamp).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
        if (!ok)
        {
            DeleteFileW(BackupPath(stamp).c_str()); RemoveCollectionFolder(stage); return false;
        }
        if (!RestoreBackup(stamp.c_str())) return false;
        LOG("Portable collection backup imported and restored.");
        return true;
    }

    bool RestoreBackup(const char* stamp)
    {
        if (!stamp || !*stamp) return false;
        std::string text;
        if (!ReadWhole(BackupPath(stamp), text)) { LOG_ERR("Backup %s could not be read.", BackupLabel(stamp).c_str()); return false; }
        if (!RestoreCollectionSnapshot(stamp)) { LOG_ERR("Collection files from backup %s could not be restored.", BackupLabel(stamp).c_str()); return false; }
        Config c;
        c.configVersion = 1;
        g_sawGatherStoneOff = false;
        g_sawLootDyes = false;
        g_sawFirstRunBannerDismissed = false;
        ParseInto(text, c);
        // A preset and a backup are saved files like any other and get the
        // same corrections. Without this, loading one written before a
        // migration put back exactly what that migration had taken out, and
        // wrote its old version number to the ini along with it.
        Migrate(c, text, true);
        Clamp(c);
        {
            std::lock_guard<std::recursive_mutex> lk(g_mutex);
            // Learned facts about the world survive a restore, as they do a
            // preset load: a backup older than them would make the player pay
            // the wasted breaks and blind gathers again.
            for (const std::string& n : g_cfg.notVeins) c.notVeins.insert(n);
            for (const auto& kv : g_cfg.nodeYields) c.nodeYields.insert(kv);
            const std::string activeProf = Paths::ActiveProfile();
            c.activeProfile = (activeProf == "Default") ? std::string() : activeProf;
            g_cfg = c;
            ++g_generation;
        }
        MarkDirty();
        LOG("Settings%s restored from the backup of %s.", BackupHasCollection(stamp) ? " and collection" : "", BackupLabel(stamp).c_str());
        return true;
    }

    // Every .ini in the old bin64 folder, copied across the first time the new
    // folder is needed and never again. The old folder is left where it is: it
    // holds the player's own files, and deleting them is not this plugin's call.
    // Once only, because a preset deleted in the menu or a backup pruned past
    // the twelfth would otherwise be copied back from it at every launch.
    static void CopyOldFolder(const wchar_t* oldName, const std::wstring& to, const char* what)
    {
        const std::wstring from = Paths::File(oldName);
        if (to == from) return;
        if (GetFileAttributesW(to.c_str()) != INVALID_FILE_ATTRIBUTES) return;
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((from + L"\\*.ini").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) return;
        CreateDirectoryW(to.c_str(), nullptr);
        int n = 0;
        do
        {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            if (CopyFileW((from + L"\\" + fd.cFileName).c_str(), (to + L"\\" + fd.cFileName).c_str(), TRUE)) ++n;
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        if (n) LOG("Copied %d %s from %ls to %ls. The old folder is no longer used and can be deleted.", n, what, from.c_str(), to.c_str());
    }

    void Claim()
    {
        g_claimed = true;
        CopyOldFolder(L"CrimsonQoL.backups", BackupDir(), "backups");
        CopyOldFolder(L"CrimsonQoL.presets", PresetDir(), "presets");
        // A blank ini was read as missing, so it is written back the same way.
        // Left blank, the copy refresh below wrote it over the AppData copy.
        if (FileTime() == 0 || g_fromCopy)
        {
            Save();
            if (g_fromCopy)
            {
                const std::wstring src = g_copySource.empty() ? CopyPath() : g_copySource;
                LOG("CrimsonQoL.ini was missing from bin64, so it was written back from %ls. A mod manager that removes or "
                    "reinstalls the plugin can take every file named after it. To start from defaults instead, delete that "
                    "copy as well as CrimsonQoL.ini.", src.c_str());
            }
            else
                LOG("Wrote default settings to %ls", Path().c_str());
            return;
        }
        // The copy follows the ini as it is now, not only as the game last saved
        // it: an edit made with the game closed, by hand or in INI Master, is
        // what a restore should bring back.
        RefreshCopy();
        // Before this session can write anything, keep the file as it was. A
        // version that changes a default, or an afternoon of fiddling, is then
        // one button away from being undone.
        std::string text;
        if (!ReadFile(text)) return;
        // Only when something changed since the newest backup. Every launch
        // used to write one and only twelve are kept, so once an ini had been
        // reset, by a mod manager reinstalling or an old build being put back,
        // twelve launches later every backup was a copy of the defaults and the
        // settings from before were gone. On 18 September 2026 all twelve on
        // this machine were the same file, written that morning.
        std::string newest, last;
        if (NewestBackup(newest, last) && last == text && CollectionSnapshotMatches(newest))
        {
            LOG("Settings unchanged since the backup of %s, so no new one was written.", BackupLabel(newest.c_str()).c_str());
            return;
        }
        const std::string stamp = StampNow("");
        if (BackupText(stamp, text))
        {
            PruneBackups();
            LOG("Settings and collection backed up as %s before this session touched them.", BackupLabel(stamp.c_str()).c_str());
        }
    }

    void MarkDirty() { g_dirty = true; g_dirtyAt = GetTickCount64(); }

    void Poll()
    {
        const ULONGLONG now = GetTickCount64();
        if (g_dirty && now - g_dirtyAt > 600) { std::lock_guard<std::recursive_mutex> lk(g_mutex); Save(); }
        if (now - g_lastCheck > 1000)
        {
            g_lastCheck = now;
            const ULONGLONG t = FileTime();
            if (t != 0 && t != g_knownTime && !g_dirty)
            {
                // A tool that rewrites the ini truncates it first, and a poll
                // that lands in that moment reads an empty file. Loading it
                // made every setting the default, ran every migration as if
                // the file were from the first version, and the save that
                // followed wrote those defaults over the player's rules. Wait
                // for the writer instead: the time is left unknown, so the
                // next poll looks again.
                std::string text;
                if (!ReadFile(text) || text.find_first_not_of(" \t\r\n") == std::string::npos) return;
                std::lock_guard<std::recursive_mutex> lk(g_mutex);
                Load();
                LOG("CrimsonQoL.ini changed on disk; reloaded.");
            }
        }
    }

    const char* KeyName(int vk)
    {
        static char name[64];
        switch (vk)
        {
        case 0:         return "not set";   // the same words the pad rows use
        case VK_INSERT: return "Insert";
        case VK_DELETE: return "Delete";
        case VK_HOME:   return "Home";
        case VK_END:    return "End";
        case VK_PRIOR:  return "Page Up";
        case VK_NEXT:   return "Page Down";
        case VK_UP:     return "Up";
        case VK_DOWN:   return "Down";
        case VK_LEFT:   return "Left";
        case VK_RIGHT:  return "Right";
        case VK_PAUSE:  return "Pause";
        case VK_SCROLL: return "Scroll Lock";
        case VK_MBUTTON: return "Mouse 3";
        case VK_XBUTTON1: return "Mouse 4";
        case VK_XBUTTON2: return "Mouse 5";
        default: break;
        }
        if (vk >= VK_F1 && vk <= VK_F24) { snprintf(name, sizeof name, "F%d", vk - VK_F1 + 1); return name; }
        UINT sc = MapVirtualKeyA(static_cast<UINT>(vk), MAPVK_VK_TO_VSC);
        if (sc && GetKeyNameTextA(static_cast<LONG>(sc << 16), name, sizeof name) > 0) return name;
        snprintf(name, sizeof name, "key 0x%02X", vk);
        return name;
    }
}
