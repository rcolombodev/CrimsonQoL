#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

// Pure, game-memory-free update-hardening helpers shared by CrimsonQoL.asi
// and ml_tests.exe (including the read-only offline PE probe).
namespace ml::compat
{
    struct PeSection
    {
        char     name[9]         = {};
        uint32_t virtualAddress  = 0;
        uint32_t virtualSize     = 0;
        uint32_t rawPtr          = 0;
        uint32_t rawSize         = 0;
        uint32_t characteristics = 0;
    };

    struct PeInfo
    {
        uint32_t               timeDateStamp = 0;
        uint32_t               sizeOfImage   = 0;
        uint64_t               imageBase     = 0;
        std::vector<PeSection> sections;
    };

    bool ParsePeHeader(const uint8_t* data, size_t size, PeInfo* out);
    bool ParsePeStampAndSize(const uint8_t* data, size_t size, uint32_t* outTds, uint32_t* outSoi);

    enum class CacheStatus
    {
        Matched,
        Missing,
        ExeChanged,
        Invalid,
    };

    CacheStatus LoadAndValidateCacheFile(const wchar_t* path,
                                         uint32_t exeTds,
                                         uint32_t exeSoi,
                                         const char* exeShaShort,
                                         size_t maxRva,
                                         std::unordered_map<std::string, uintptr_t>* outRvas,
                                         std::string* outDetail);

    bool WriteCacheFile(const wchar_t* path,
                        uint32_t exeTds,
                        uint32_t exeSoi,
                        const char* exeShaShort,
                        const std::unordered_map<std::string, uintptr_t>& rvas);

    struct Wh2Offsets
    {
        unsigned invKey          = 0;
        unsigned reqInvKey       = 0;
        unsigned init3FE         = 0;
        unsigned active401       = 0;
        unsigned mode409         = 0;
        unsigned dstContainerKey = 0;
        bool     valid           = false;
    };

    bool FindBaseOpenCalls(const uint8_t* openBuf, size_t openLen, uint64_t openRva,
                           std::vector<uint64_t>* outTargets);

    bool ExtractWarehouse2Offsets(const uint8_t* updateBuf, size_t updateLen,
                                  const uint8_t* openBuf, size_t openLen,
                                  const uint8_t* baseOpenBuf, size_t baseOpenLen,
                                  Wh2Offsets* out);

    bool DecodeStrideInstruction(const uint8_t* p, size_t avail, unsigned* outStride, size_t* outLen);
    bool ExtractBucketMoveRuleStride(const uint8_t* buf, size_t len, unsigned* outStride);

    bool DecodeUtf16LabelStubAt(const uint8_t* code, size_t avail, uint64_t instrRva, uint64_t* outTargetRva);
    bool ExtractInteractionGlobalFromCode(const uint8_t* fnCode, size_t len, uint64_t fnRva, uint64_t* outGlobalRva);
    bool ExtractUserManagerGlobalFromHelper(const uint8_t* fnCode, size_t len, uint64_t fnRva, uint64_t* outGlobalRva);
    bool DecodeManagerSetterAndClear(const uint8_t* slot2Buf, size_t slot2Len, uint64_t slot2Rva,
                                     const uint8_t* slot3Buf, size_t slot3Len, uint64_t slot3Rva,
                                     uint64_t* outGlobalRva);

    // Read-only PE image backed by a byte buffer (no LoadLibrary, no code execution).
    class ReadOnlyPeImage
    {
    public:
        bool LoadFromFile(const wchar_t* path, std::string* outErr = nullptr);
        bool LoadFromMemory(std::vector<uint8_t> bytes, std::string* outErr = nullptr);

        const PeInfo& Info() const { return m_info; }
        const std::vector<uint8_t>& Bytes() const { return m_bytes; }

        bool RvaToOffset(uint64_t rva, size_t* outOff) const;
        bool IsExecRva(uint64_t rva) const;
        bool IsWritableDataRva(uint64_t rva) const;
        bool ReadBytes(uint64_t rva, void* out, size_t n) const;
        bool ReadU64(uint64_t rva, uint64_t* out) const;
        bool ReadPtrRva(uint64_t rva, uint64_t* outTargetRva) const;

        bool MatchPatternAtRva(uint64_t rva, const char* pattern) const;
        std::vector<uint64_t> FindPatternInExec(const char* pattern, size_t maxHits = 16) const;
        uint64_t FindStringInData(const char* exactStr) const;
        std::vector<uint64_t> FindRttiVtables(const char* decoratedName, size_t maxOut = 16) const;
        std::vector<uint64_t> FindVtablesBySlot(unsigned slotIndex, uint64_t targetRva, size_t maxOut = 16) const;

        bool FindConditionByLabelInImage(const char* label,
                                         uint64_t* outCondFnRva,
                                         uint64_t* outLabelSlotRva,
                                         uint64_t* outStubRva = nullptr,
                                         uint64_t* outStrRva = nullptr) const;
        bool InteractionGlobalFromHasSlotInImage(uint64_t labelSlotRva, uint64_t* outGlobalRva) const;
        uint64_t FindTableGlobalByStringXrefInImage(const char* tableName, uint64_t excludeRva = 0, int* outVotes = nullptr) const;
        bool FindTableGlobalByVtableSlotInImage(const char* tableName,
                                                uint64_t* outGlobalRva,
                                                uint64_t* outSlot4FnRva = nullptr,
                                                uint64_t* outSlot2FnRva = nullptr) const;
        bool FindUserManagerGlobalInImage(uint64_t* outGlobalRva,
                                          uint64_t* outSlotFnRva = nullptr,
                                          uint64_t* outHelperRva = nullptr) const;

    private:
        std::vector<uint8_t> m_bytes;
        PeInfo               m_info;
    };

    // Offline read-only compatibility probe against CrimsonDesert.exe.
    // Returns 0 if all required checks are OK/FALLBACK, 1 if any FAIL.
    int RunOfflineExeProbe(const wchar_t* exePath);

    // Startup [compat] summary registry.
    enum class CompatState
    {
        Unknown,
        Ok,
        Fallback,
        Fail,
    };

    void ResetCompatStatus();
    void SetCompatStatus(const char* name, CompatState st, const char* detail);
    void LogCompatSummary();
}
