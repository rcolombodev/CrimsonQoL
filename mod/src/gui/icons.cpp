#include "icons.h"

#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../core/log.h"
#include "../core/paths.h"

namespace ml::gui
{
    namespace
    {
        struct IconLoc
        {
            uint32_t offset   = 0;
            uint32_t size     = 0;
            uint8_t  pazIdx   = 0;
            uint8_t  compType = 0;
        };

        struct DecodedIcon
        {
            uint32_t             key             = 0;
            uint32_t             width           = 0;
            uint32_t             height          = 0;
            DXGI_FORMAT          format          = DXGI_FORMAT_UNKNOWN;
            uint32_t             rowBytes        = 0;
            uint32_t             numRows         = 0;
            uint32_t             alignedRowPitch = 0;
            bool                 skipped         = false;
            std::vector<uint8_t> pixels; // padded per row to alignedRowPitch
        };

        struct ReqItem
        {
            uint32_t key      = 0;
            uint64_t reqFrame = 0;
        };

        struct CacheSlot
        {
            bool                        occupied      = false;
            uint32_t                    key           = 0;
            ID3D12Resource*             tex           = nullptr;
            D3D12_CPU_DESCRIPTOR_HANDLE cpu           = {};
            D3D12_GPU_DESCRIPTOR_HANDLE gpu           = {};
            uint64_t                    lastUsedFrame = 0;
            uint64_t                    lastUsedFence = 0;
        };

        enum class KeyState : uint8_t
        {
            Pending = 0,
            Ready   = 1,
            Missing = 2,
        };

        struct KeyEntry
        {
            KeyState    state = KeyState::Pending;
            int         slot  = -1;
            ImTextureID texId = 0;
        };

        struct RetiredRes
        {
            ID3D12Resource* res         = nullptr;
            uint64_t        retireFence = 0;
        };

        struct RingAlloc
        {
            UINT64 offset = 0;
            UINT64 size   = 0;
            UINT64 fence  = 0;
        };

        static constexpr UINT64      kUploadRingBytes = 8ull * 1024ull * 1024ull;
        static ID3D12Resource*       g_ringBuf    = nullptr;
        static uint8_t*              g_ringMapped = nullptr;
        static UINT64                g_ringHead   = 0;
        static UINT64                g_ringTail   = 0;
        static std::deque<RingAlloc> g_ringInFlight;

        static ID3D12Device*         g_dev        = nullptr;
        static ID3D12DescriptorHeap* g_srvHeap    = nullptr;
        static UINT                  g_firstSlot  = 0;
        static UINT                  g_slotCount  = 0;
        static UINT                  g_descInc    = 0;
        static D3D12_CPU_DESCRIPTOR_HANDLE g_cpuBase = {};
        static D3D12_GPU_DESCRIPTOR_HANDLE g_gpuBase = {};

        static std::vector<CacheSlot>                    g_slots;
        static std::unordered_map<uint32_t, KeyEntry>    g_cache;
        static std::vector<RetiredRes>                   g_retired;

        static uint64_t g_frameIdx       = 1;
        static std::atomic<uint64_t> g_curFrameAtomic{ 1 };
        static uint64_t g_curSubmitFence = 1;
        static uint64_t g_completedFence = 0;

        static std::mutex                                g_workMu;
        static std::condition_variable                   g_workCv;
        static std::atomic<bool>                         g_stop{ false };
        static std::atomic<int>                          g_mappedCount{ 0 };
        static std::atomic<bool>                         g_indexReady{ false };
        static std::deque<ReqItem>                       g_reqQueue;
        static std::deque<DecodedIcon>                   g_readyQueue;
        static std::unordered_set<uint32_t>              g_queuedKeys;
        static std::unordered_map<uint32_t, uint64_t>    g_lastReqFrame;
        static std::thread                               g_worker;

        static std::unordered_map<uint32_t, IconLoc>     g_iconIndex; // worker-owned after build
        static std::wstring                              g_pakDir;
        static std::unordered_map<uint8_t, FILE*>        g_pazFiles;

        static uint32_t ReadU32(const uint8_t* p)
        {
            uint32_t v = 0;
            std::memcpy(&v, p, 4);
            return v;
        }

        static bool DecodeTrie(const uint8_t* buf, size_t len, std::unordered_map<uint32_t, std::string>& out)
        {
            size_t i = 0;
            while (i < len)
            {
                const uint32_t start = static_cast<uint32_t>(i);
                uint32_t delta = 0;
                int shift = 0;
                while (i < len)
                {
                    const uint8_t b = buf[i++];
                    delta |= static_cast<uint32_t>(b & 0x7Fu) << shift;
                    if ((b & 0x80u) == 0) break;
                    shift += 7;
                    if (shift > 28) return false;
                }
                if (i >= len) return false;
                const uint8_t slen = buf[i++];
                if (i + slen > len) return false;

                std::string s;
                if (delta > 0)
                {
                    if (delta > start) return false;
                    auto pit = out.find(start - delta);
                    if (pit == out.end()) return false;
                    s.reserve(pit->second.size() + slen);
                    s = pit->second;
                }
                s.append(reinterpret_cast<const char*>(buf + i), slen);
                i += slen;
                out.emplace(start, std::move(s));
            }
            return true;
        }

        static std::string ToLowerAscii(std::string s)
        {
            for (char& c : s)
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            return s;
        }

        static std::wstring FindPakDir()
        {
            const std::wstring& dir = Paths::Dir();
            if (dir.empty()) return {};
            const std::wstring parent0012 = dir + L"..\\0012\\";
            if (GetFileAttributesW((parent0012 + L"0.pamt").c_str()) != INVALID_FILE_ATTRIBUTES)
                return parent0012;
            const std::wstring local0012 = dir + L"0012\\";
            if (GetFileAttributesW((local0012 + L"0.pamt").c_str()) != INVALID_FILE_ATTRIBUTES)
                return local0012;
            return {};
        }

        static bool BuildIconIndex()
        {
            g_pakDir = FindPakDir();
            if (g_pakDir.empty())
            {
                LOG("[icons] 0012/0.pamt not found beside game folder; using vector icon fallbacks.");
                return false;
            }

            std::string mapText;
            bool fromFile = false;
            if (!Paths::ReadDataText(L"MasterLooter.itemicons.tsv", L"ML_ITEMICONS_TSV", mapText, &fromFile))
            {
                LOG("[icons] MasterLooter.itemicons.tsv unavailable.");
                return false;
            }

            // Parse TSV: key \t basename
            std::unordered_map<std::string, std::vector<uint32_t>> nameToKeys;
            nameToKeys.reserve(8192);
            size_t pos = 0;
            bool header = true;
            while (pos < mapText.size())
            {
                size_t eol = mapText.find('\n', pos);
                if (eol == std::string::npos) eol = mapText.size();
                size_t lineLen = eol - pos;
                if (lineLen > 0 && mapText[pos + lineLen - 1] == '\r') --lineLen;
                if (lineLen > 0)
                {
                    if (header && mapText.compare(pos, 4, "key\t") == 0)
                    {
                        header = false;
                    }
                    else
                    {
                        header = false;
                        const char* line = mapText.data() + pos;
                        const char* tab = static_cast<const char*>(std::memchr(line, '\t', lineLen));
                        if (tab)
                        {
                            const uint32_t key = static_cast<uint32_t>(std::strtoul(line, nullptr, 10));
                            const size_t nameStart = static_cast<size_t>((tab + 1) - line);
                            if (key && nameStart < lineLen)
                            {
                                std::string iconName = ToLowerAscii(std::string(line + nameStart, lineLen - nameStart));
                                nameToKeys[std::move(iconName)].push_back(key);
                            }
                        }
                    }
                }
                pos = (eol < mapText.size()) ? (eol + 1) : eol;
            }

            // Read 0012/0.pamt
            const std::wstring pamtPath = g_pakDir + L"0.pamt";
            FILE* f = _wfopen(pamtPath.c_str(), L"rb");
            if (!f)
            {
                LOG("[icons] failed to open 0012/0.pamt");
                return false;
            }
            std::fseek(f, 0, SEEK_END);
            const long fsize = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            if (fsize < 32 || fsize > 64 * 1024 * 1024)
            {
                std::fclose(f);
                return false;
            }
            std::vector<uint8_t> d(static_cast<size_t>(fsize));
            if (std::fread(d.data(), 1, d.size(), f) != d.size())
            {
                std::fclose(f);
                return false;
            }
            std::fclose(f);

            const size_t sz = d.size();
            const uint32_t pazCount = ReadU32(d.data() + 4);
            if (pazCount == 0 || pazCount > 1024) return false;
            size_t off = 16 + static_cast<size_t>(pazCount) * 12 - 4;
            if (off + 8 > sz) return false;

            const uint32_t ftSize = ReadU32(d.data() + off); off += 4;
            if (off + ftSize + 4 > sz) return false;
            const uint8_t* ftPtr = d.data() + off; off += ftSize;

            const uint32_t ntSize = ReadU32(d.data() + off); off += 4;
            if (off + ntSize + 4 > sz) return false;
            const uint8_t* ntPtr = d.data() + off; off += ntSize;

            const uint32_t frCount = ReadU32(d.data() + off); off += 4;
            if (off + static_cast<size_t>(frCount) * 16 + 4 > sz) return false;
            const uint8_t* frPtr = d.data() + off; off += static_cast<size_t>(frCount) * 16;

            const uint32_t flCount = ReadU32(d.data() + off); off += 4;
            if (off + static_cast<size_t>(flCount) * 20 + 4 > sz) return false;
            const uint8_t* flPtr = d.data() + off; off += static_cast<size_t>(flCount) * 20;

            const uint32_t etSize = ReadU32(d.data() + off); off += 4;
            if (off + etSize > sz) return false;
            const uint8_t* etPtr = d.data() + off;

            std::vector<std::string> exts;
            {
                size_t p = 0;
                while (p <= etSize)
                {
                    size_t nul = p;
                    while (nul < etSize && etPtr[nul] != 0) ++nul;
                    exts.emplace_back(reinterpret_cast<const char*>(etPtr + p), nul - p);
                    p = nul + 1;
                    if (nul == etSize) break;
                }
            }

            std::unordered_map<uint32_t, std::string> fnames, nnames;
            fnames.reserve(frCount + 16);
            nnames.reserve(flCount / 4 + 64);
            if (!DecodeTrie(ftPtr, ftSize, fnames) || !DecodeTrie(ntPtr, ntSize, nnames))
            {
                LOG("[icons] trie decode failed on 0012/0.pamt");
                return false;
            }

            g_iconIndex.clear();
            g_iconIndex.reserve(nameToKeys.size());
            for (uint32_t fi = 0; fi < frCount; ++fi)
            {
                const uint8_t* frec = frPtr + static_cast<size_t>(fi) * 16;
                const uint32_t fto      = ReadU32(frec + 4);
                const uint32_t firstIdx = ReadU32(frec + 8);
                const uint32_t fileCnt  = ReadU32(frec + 12);
                auto fit = fnames.find(fto);
                if (fit == fnames.end()) continue;
                const std::string fpath = ToLowerAscii(fit->second);
                const bool okDir = (fpath.find("ui/texture/icon") != std::string::npos ||
                                    fpath.find("ui/texture/image/horseimage") != std::string::npos ||
                                    fpath.find("ui/texture/image/pet") != std::string::npos ||
                                    fpath.find("ui/texture/image/portraitimage") != std::string::npos);
                if (!okDir) continue;

                for (uint32_t j = 0; j < fileCnt; ++j)
                {
                    if (firstIdx + j >= flCount) break;
                    const uint8_t* rec = flPtr + static_cast<size_t>(firstIdx + j) * 20;
                    const uint32_t nto      = ReadU32(rec + 0);
                    const uint32_t pazOff   = ReadU32(rec + 4);
                    const uint32_t origSize = ReadU32(rec + 12);
                    const uint8_t  pazIdx   = rec[16];
                    const uint8_t  compType = rec[18];
                    const uint8_t  extIdx   = rec[19];

                    if (compType != 1 || origSize < 128) continue;
                    if (extIdx >= exts.size() || exts[extIdx] != ".dds") continue;

                    auto nit = nnames.find(nto);
                    if (nit == nnames.end()) continue;
                    const std::string iconName = ToLowerAscii(nit->second);
                    auto kit = nameToKeys.find(iconName);
                    if (kit == nameToKeys.end()) continue;

                    IconLoc loc;
                    loc.offset   = pazOff;
                    loc.size     = origSize;
                    loc.pazIdx   = pazIdx;
                    loc.compType = compType;
                    for (uint32_t key : kit->second)
                        g_iconIndex[key] = loc;
                }
            }

            g_mappedCount.store(static_cast<int>(g_iconIndex.size()), std::memory_order_release);
            LOG("[icons] indexed %d item DDS icons from 0012/0.pamt (%s)",
                static_cast<int>(g_iconIndex.size()), fromFile ? "file" : "embedded");
            return !g_iconIndex.empty();
        }

        static FILE* OpenPaz(uint8_t pazIdx)
        {
            auto it = g_pazFiles.find(pazIdx);
            if (it != g_pazFiles.end()) return it->second;

            wchar_t name[32];
            swprintf_s(name, L"%u.paz", static_cast<unsigned>(pazIdx));
            const std::wstring path = g_pakDir + name;
            FILE* f = _wfopen(path.c_str(), L"rb");
            if (f) std::setvbuf(f, nullptr, _IONBF, 0);
            g_pazFiles[pazIdx] = f;
            return f;
        }

        static bool DecodeDds(uint32_t key, const std::vector<uint8_t>& raw, DecodedIcon& out)
        {
            if (raw.size() < 128) return false;
            if (std::memcmp(raw.data(), "DDS ", 4) != 0) return false;

            const uint32_t height  = ReadU32(raw.data() + 12);
            const uint32_t width   = ReadU32(raw.data() + 16);
            const uint32_t pfFlags = ReadU32(raw.data() + 80);
            const uint32_t fourCC  = ReadU32(raw.data() + 84);
            const uint32_t bpp     = ReadU32(raw.data() + 88);
            const uint32_t rMask   = ReadU32(raw.data() + 92);
            if (width == 0 || height == 0 || width > 2048 || height > 2048) return false;

            size_t dataOff = 128;
            DXGI_FORMAT fmt = DXGI_FORMAT_UNKNOWN;
            uint32_t blockBytes = 0;

            if (fourCC == 0x31545844)      { fmt = DXGI_FORMAT_BC1_UNORM; blockBytes = 8;  } // DXT1
            else if (fourCC == 0x33545844) { fmt = DXGI_FORMAT_BC2_UNORM; blockBytes = 16; } // DXT3
            else if (fourCC == 0x35545844) { fmt = DXGI_FORMAT_BC3_UNORM; blockBytes = 16; } // DXT5
            else if (fourCC == 0x30315844 && raw.size() >= 148) // DX10
            {
                const uint32_t dx10Fmt = ReadU32(raw.data() + 128);
                dataOff = 148;
                switch (dx10Fmt)
                {
                    case 71: case 72: fmt = DXGI_FORMAT_BC1_UNORM;    blockBytes = 8;  break;
                    case 74: case 75: fmt = DXGI_FORMAT_BC2_UNORM;    blockBytes = 16; break;
                    case 77: case 78: fmt = DXGI_FORMAT_BC3_UNORM;    blockBytes = 16; break;
                    case 98: case 99: fmt = DXGI_FORMAT_BC7_UNORM;    blockBytes = 16; break;
                    case 28: case 29: fmt = DXGI_FORMAT_R8G8B8A8_UNORM; blockBytes = 0; break;
                    case 87: case 91: fmt = DXGI_FORMAT_B8G8R8A8_UNORM; blockBytes = 0; break;
                    default: break;
                }
            }
            else if (fourCC == 0 && (pfFlags & 0x40u) && bpp == 32)
            {
                fmt = (rMask == 0x000000FFu) ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM;
                blockBytes = 0;
            }

            if (fmt == DXGI_FORMAT_UNKNOWN) return false;

            uint32_t rowBytes = 0;
            uint32_t numRows  = 0;
            if (blockBytes > 0)
            {
                const uint32_t bw = (width + 3u) / 4u;
                const uint32_t bh = (height + 3u) / 4u;
                rowBytes = bw * blockBytes;
                numRows  = bh;
            }
            else
            {
                rowBytes = width * 4u;
                numRows  = height;
            }

            const size_t srcTotal = static_cast<size_t>(rowBytes) * numRows;
            if (dataOff + srcTotal > raw.size()) return false;

            const uint32_t alignedPitch = (rowBytes + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u)
                                          & ~(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u);

            out.key             = key;
            out.width           = width;
            out.height          = height;
            out.format          = fmt;
            out.rowBytes        = rowBytes;
            out.numRows         = numRows;
            out.alignedRowPitch = alignedPitch;
            out.pixels.resize(static_cast<size_t>(alignedPitch) * numRows, 0);

            const uint8_t* src = raw.data() + dataOff;
            for (uint32_t r = 0; r < numRows; ++r)
            {
                std::memcpy(out.pixels.data() + static_cast<size_t>(r) * alignedPitch,
                            src + static_cast<size_t>(r) * rowBytes,
                            rowBytes);
            }
            return true;
        }

        static void WorkerMain()
        {
            const bool ok = BuildIconIndex();
            g_indexReady.store(ok, std::memory_order_release);

            std::vector<uint8_t> rawBuf;
            int failLogs = 0;
            while (true)
            {
                std::vector<ReqItem> batch;
                {
                    std::unique_lock<std::mutex> lk(g_workMu);
                    g_workCv.wait(lk, [] {
                        return g_stop.load(std::memory_order_acquire) || !g_reqQueue.empty();
                    });
                    if (g_stop.load(std::memory_order_acquire)) break;
                    // LIFO: serve most recently visible items on screen first so fast scrolling never lags visible tiles.
                    while (!g_reqQueue.empty() && batch.size() < 64)
                    {
                        batch.push_back(g_reqQueue.back());
                        g_reqQueue.pop_back();
                    }
                }

                const uint64_t liveFrame = g_curFrameAtomic.load(std::memory_order_acquire);
                for (const ReqItem& req : batch)
                {
                    if (g_stop.load(std::memory_order_acquire)) break;

                    // Drop only items not seen on screen for >60 frames; active pending items refresh g_lastReqFrame each frame.
                    uint64_t seenAt = req.reqFrame;
                    {
                        std::lock_guard<std::mutex> lk(g_workMu);
                        const auto lfit = g_lastReqFrame.find(req.key);
                        if (lfit != g_lastReqFrame.end()) seenAt = lfit->second;
                    }
                    if (seenAt + 60 < liveFrame)
                    {
                        DecodedIcon sk;
                        sk.key = req.key;
                        sk.skipped = true;
                        std::lock_guard<std::mutex> lk(g_workMu);
                        g_readyQueue.push_back(std::move(sk));
                        continue;
                    }

                    DecodedIcon dec;
                    bool loaded = false;
                    if (ok)
                    {
                        auto it = g_iconIndex.find(req.key);
                        if (it != g_iconIndex.end() && it->second.compType == 1)
                        {
                            FILE* pf = OpenPaz(it->second.pazIdx);
                            if (pf && _fseeki64(pf, static_cast<int64_t>(it->second.offset), SEEK_SET) == 0)
                            {
                                rawBuf.resize(it->second.size);
                                if (std::fread(rawBuf.data(), 1, it->second.size, pf) == it->second.size)
                                    loaded = DecodeDds(req.key, rawBuf, dec);
                                else if (failLogs < 5)
                                {
                                    ++failLogs;
                                    LOG_ERR("[icons] fread failed key=%u paz=%u off=%u sz=%u", req.key, it->second.pazIdx, it->second.offset, it->second.size);
                                }
                            }
                            else if (failLogs < 5)
                            {
                                ++failLogs;
                                LOG_ERR("[icons] open/seek failed key=%u paz=%u pf=%p", req.key, it->second.pazIdx, pf);
                            }
                        }
                    }

                    std::lock_guard<std::mutex> lk(g_workMu);
                    if (!loaded)
                    {
                        dec.key = req.key;
                        dec.format = DXGI_FORMAT_UNKNOWN; // signals Missing to main thread
                    }
                    g_readyQueue.push_back(std::move(dec));
                }
            }

            for (auto& kv : g_pazFiles)
                if (kv.second) std::fclose(kv.second);
            g_pazFiles.clear();
            g_iconIndex.clear();
        }

        static bool EnsureUploadRing()
        {
            if (g_ringBuf && g_ringMapped) return true;
            if (!g_dev) return false;

            D3D12_HEAP_PROPERTIES uploadHeap = {};
            uploadHeap.Type = D3D12_HEAP_TYPE_UPLOAD;

            D3D12_RESOURCE_DESC bufDesc = {};
            bufDesc.Dimension        = D3D12_RESOURCE_DIMENSION_BUFFER;
            bufDesc.Width            = kUploadRingBytes;
            bufDesc.Height           = 1;
            bufDesc.DepthOrArraySize = 1;
            bufDesc.MipLevels        = 1;
            bufDesc.Format           = DXGI_FORMAT_UNKNOWN;
            bufDesc.SampleDesc.Count = 1;
            bufDesc.Layout           = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

            if (FAILED(g_dev->CreateCommittedResource(
                    &uploadHeap, D3D12_HEAP_FLAG_NONE, &bufDesc,
                    D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&g_ringBuf))))
            {
                g_ringBuf = nullptr;
                return false;
            }

            void* mapped = nullptr;
            D3D12_RANGE noRead{ 0, 0 };
            if (FAILED(g_ringBuf->Map(0, &noRead, &mapped)) || !mapped)
            {
                g_ringBuf->Release();
                g_ringBuf = nullptr;
                return false;
            }
            g_ringMapped = static_cast<uint8_t*>(mapped);
            g_ringHead   = 0;
            g_ringTail   = 0;
            g_ringInFlight.clear();
            return true;
        }

        static void ReclaimRing(UINT64 completedFence)
        {
            while (!g_ringInFlight.empty() && g_ringInFlight.front().fence <= completedFence)
                g_ringInFlight.pop_front();
            if (g_ringInFlight.empty())
            {
                g_ringHead = 0;
                g_ringTail = 0;
            }
            else
            {
                g_ringTail = g_ringInFlight.front().offset;
            }
        }

        static bool AllocRing(UINT64 bytes, UINT64 align, UINT64 submitFence, UINT64& outOffset)
        {
            if (bytes == 0 || bytes > kUploadRingBytes) return false;
            if (!EnsureUploadRing()) return false;

            const UINT64 mask = align - 1;
            if (g_ringInFlight.empty())
            {
                outOffset  = 0;
                g_ringTail = 0;
                g_ringHead = bytes;
                g_ringInFlight.push_back(RingAlloc{ outOffset, bytes, submitFence });
                return true;
            }

            const UINT64 alignedHead = (g_ringHead + mask) & ~mask;
            if (g_ringHead >= g_ringTail)
            {
                if (alignedHead + bytes <= kUploadRingBytes)
                {
                    outOffset  = alignedHead;
                    g_ringHead = alignedHead + bytes;
                }
                else if (bytes <= g_ringTail)
                {
                    outOffset  = 0;
                    g_ringHead = bytes;
                }
                else
                {
                    return false;
                }
            }
            else
            {
                if (alignedHead + bytes <= g_ringTail)
                {
                    outOffset  = alignedHead;
                    g_ringHead = alignedHead + bytes;
                }
                else
                {
                    return false;
                }
            }

            g_ringInFlight.push_back(RingAlloc{ outOffset, bytes, submitFence });
            return true;
        }

        static void ReclaimRetired(UINT64 completedFence)
        {
            ReclaimRing(completedFence);
            size_t writeIdx = 0;
            for (size_t i = 0; i < g_retired.size(); ++i)
            {
                if (g_retired[i].retireFence <= completedFence)
                {
                    if (g_retired[i].res) g_retired[i].res->Release();
                }
                else
                {
                    g_retired[writeIdx++] = g_retired[i];
                }
            }
            g_retired.resize(writeIdx);
        }

        static int AllocOrEvictSlot(UINT64 completedFence)
        {
            for (int i = 0; i < static_cast<int>(g_slots.size()); ++i)
            {
                if (!g_slots[i].occupied)
                    return i;
            }

            // Pick LRU slot whose texture & SRV descriptor are no longer referenced by any in-flight GPU work.
            int bestIdx = -1;
            uint64_t bestFrame = UINT64_MAX;
            for (int i = 0; i < static_cast<int>(g_slots.size()); ++i)
            {
                if (g_slots[i].lastUsedFence <= completedFence && g_slots[i].lastUsedFrame < bestFrame)
                {
                    bestFrame = g_slots[i].lastUsedFrame;
                    bestIdx   = i;
                }
            }
            if (bestIdx < 0) return -1;

            CacheSlot& victim = g_slots[bestIdx];
            if (victim.key)
                g_cache.erase(victim.key);
            if (victim.tex)
            {
                victim.tex->Release(); // safe: lastUsedFence <= completedFence
                victim.tex = nullptr;
            }
            victim.occupied = false;
            victim.key = 0;
            return bestIdx;
        }
    }

    void IconsInit(ID3D12Device* dev, ID3D12DescriptorHeap* srvHeap, UINT firstSlot, UINT slotCount)
    {
        IconsShutdown();
        if (!dev || !srvHeap || slotCount == 0) return;

        g_dev       = dev;
        g_srvHeap   = srvHeap;
        g_firstSlot = firstSlot;
        g_slotCount = slotCount;
        g_descInc   = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        g_cpuBase   = srvHeap->GetCPUDescriptorHandleForHeapStart();
        g_gpuBase   = srvHeap->GetGPUDescriptorHandleForHeapStart();

        g_slots.assign(slotCount, CacheSlot{});
        for (UINT i = 0; i < slotCount; ++i)
        {
            const SIZE_T offsetBytes = static_cast<SIZE_T>(firstSlot + i) * g_descInc;
            g_slots[i].cpu.ptr = g_cpuBase.ptr + offsetBytes;
            g_slots[i].gpu.ptr = g_gpuBase.ptr + offsetBytes;
        }
        g_cache.clear();
        g_cache.reserve(2048);

        g_stop.store(false, std::memory_order_release);
        g_worker = std::thread(WorkerMain);
    }

    void IconsShutdown()
    {
        g_stop.store(true, std::memory_order_release);
        g_workCv.notify_all();
        if (g_worker.joinable())
            g_worker.join();

        {
            std::lock_guard<std::mutex> lk(g_workMu);
            g_reqQueue.clear();
            g_readyQueue.clear();
            g_queuedKeys.clear();
            g_lastReqFrame.clear();
        }

        for (auto& s : g_slots)
        {
            if (s.tex) { s.tex->Release(); s.tex = nullptr; }
            s.occupied = false;
        }
        g_slots.clear();
        g_cache.clear();

        for (auto& r : g_retired)
            if (r.res) r.res->Release();
        g_retired.clear();

        if (g_ringBuf)
        {
            if (g_ringMapped)
            {
                g_ringBuf->Unmap(0, nullptr);
                g_ringMapped = nullptr;
            }
            g_ringBuf->Release();
            g_ringBuf = nullptr;
        }
        g_ringHead = 0;
        g_ringTail = 0;
        g_ringInFlight.clear();

        g_dev        = nullptr;
        g_srvHeap    = nullptr;
        g_slotCount  = 0;
        g_indexReady.store(false, std::memory_order_release);
        g_mappedCount.store(0, std::memory_order_release);
    }

    void IconsBeginFrame(UINT64 nextSubmitFence, UINT64 completedFence)
    {
        ++g_frameIdx;
        g_curFrameAtomic.store(g_frameIdx, std::memory_order_release);
        g_curSubmitFence = nextSubmitFence;
        g_completedFence = completedFence;
        ReclaimRetired(completedFence);
    }

    void IconsUpload(ID3D12GraphicsCommandList* cmdList, UINT64 nextSubmitFence, UINT64 completedFence)
    {
        if (!g_dev || !cmdList || g_slots.empty()) return;
        g_curSubmitFence = nextSubmitFence;
        g_completedFence = completedFence;
        ReclaimRetired(completedFence);

        std::vector<DecodedIcon> todo;
        {
            std::lock_guard<std::mutex> lk(g_workMu);
            while (!g_readyQueue.empty() && todo.size() < 64)
            {
                todo.push_back(std::move(g_readyQueue.front()));
                g_readyQueue.pop_front();
            }
        }
        if (todo.empty()) return;

        std::vector<D3D12_RESOURCE_BARRIER> barriers;
        barriers.reserve(todo.size());

        for (const DecodedIcon& dec : todo)
        {
            if (dec.skipped)
            {
                g_cache.erase(dec.key);
                std::lock_guard<std::mutex> lk(g_workMu);
                g_queuedKeys.erase(dec.key);
                g_lastReqFrame.erase(dec.key);
                continue;
            }
            if (dec.format == DXGI_FORMAT_UNKNOWN || dec.pixels.empty())
            {
                KeyEntry& ke = g_cache[dec.key];
                ke.state = KeyState::Missing;
                ke.texId = 0;
                std::lock_guard<std::mutex> lk(g_workMu);
                g_queuedKeys.erase(dec.key);
                g_lastReqFrame.erase(dec.key);
                continue;
            }

            const int slotIdx = AllocOrEvictSlot(completedFence);
            if (slotIdx < 0)
            {
                // Push back to try next frame when in-flight fences advance.
                std::lock_guard<std::mutex> lk(g_workMu);
                // Erase from queued so it can be re-requested cleanly if needed.
                g_cache.erase(dec.key);
                g_queuedKeys.erase(dec.key);
                g_lastReqFrame.erase(dec.key);
                continue;
            }

            D3D12_HEAP_PROPERTIES defaultHeap = {};
            defaultHeap.Type = D3D12_HEAP_TYPE_DEFAULT;

            D3D12_RESOURCE_DESC texDesc = {};
            texDesc.Dimension        = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            texDesc.Width            = dec.width;
            texDesc.Height           = dec.height;
            texDesc.DepthOrArraySize = 1;
            texDesc.MipLevels        = 1;
            texDesc.Format           = dec.format;
            texDesc.SampleDesc.Count = 1;
            texDesc.Layout           = D3D12_TEXTURE_LAYOUT_UNKNOWN;

            ID3D12Resource* tex = nullptr;
            if (FAILED(g_dev->CreateCommittedResource(
                    &defaultHeap, D3D12_HEAP_FLAG_NONE, &texDesc,
                    D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&tex))))
            {
                g_cache.erase(dec.key);
                std::lock_guard<std::mutex> lk(g_workMu);
                g_queuedKeys.erase(dec.key);
                g_lastReqFrame.erase(dec.key);
                continue;
            }

            const UINT64 uploadBytes = static_cast<UINT64>(dec.alignedRowPitch) * dec.numRows;
            ID3D12Resource* srcRes   = nullptr;
            UINT64          srcOff   = 0;
            ID3D12Resource* fallback = nullptr;

            if (AllocRing(uploadBytes, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT, nextSubmitFence, srcOff))
            {
                std::memcpy(g_ringMapped + srcOff, dec.pixels.data(), static_cast<size_t>(uploadBytes));
                srcRes = g_ringBuf;
            }
            else
            {
                // Safe fallback if icon exceeds free space in the ring buffer.
                D3D12_HEAP_PROPERTIES uploadHeap = {};
                uploadHeap.Type = D3D12_HEAP_TYPE_UPLOAD;

                D3D12_RESOURCE_DESC bufDesc = {};
                bufDesc.Dimension        = D3D12_RESOURCE_DIMENSION_BUFFER;
                bufDesc.Width            = uploadBytes;
                bufDesc.Height           = 1;
                bufDesc.DepthOrArraySize = 1;
                bufDesc.MipLevels        = 1;
                bufDesc.Format           = DXGI_FORMAT_UNKNOWN;
                bufDesc.SampleDesc.Count = 1;
                bufDesc.Layout           = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

                if (FAILED(g_dev->CreateCommittedResource(
                        &uploadHeap, D3D12_HEAP_FLAG_NONE, &bufDesc,
                        D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&fallback))))
                {
                    tex->Release();
                    g_cache.erase(dec.key);
                    std::lock_guard<std::mutex> lk(g_workMu);
                    g_queuedKeys.erase(dec.key);
                    g_lastReqFrame.erase(dec.key);
                    continue;
                }

                void* mapped = nullptr;
                D3D12_RANGE noRead{ 0, 0 };
                if (FAILED(fallback->Map(0, &noRead, &mapped)) || !mapped)
                {
                    fallback->Release();
                    tex->Release();
                    g_cache.erase(dec.key);
                    std::lock_guard<std::mutex> lk(g_workMu);
                    g_queuedKeys.erase(dec.key);
                    g_lastReqFrame.erase(dec.key);
                    continue;
                }
                std::memcpy(mapped, dec.pixels.data(), static_cast<size_t>(uploadBytes));
                fallback->Unmap(0, nullptr);
                srcRes = fallback;
                srcOff = 0;
            }

            D3D12_TEXTURE_COPY_LOCATION srcLoc = {};
            srcLoc.pResource                          = srcRes;
            srcLoc.Type                               = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            srcLoc.PlacedFootprint.Offset             = srcOff;
            srcLoc.PlacedFootprint.Footprint.Format   = dec.format;
            srcLoc.PlacedFootprint.Footprint.Width    = dec.width;
            srcLoc.PlacedFootprint.Footprint.Height   = dec.height;
            srcLoc.PlacedFootprint.Footprint.Depth    = 1;
            srcLoc.PlacedFootprint.Footprint.RowPitch = dec.alignedRowPitch;

            D3D12_TEXTURE_COPY_LOCATION dstLoc = {};
            dstLoc.pResource        = tex;
            dstLoc.Type             = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            dstLoc.SubresourceIndex = 0;

            cmdList->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, nullptr);

            D3D12_RESOURCE_BARRIER b = {};
            b.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b.Transition.pResource   = tex;
            b.Transition.Subresource = 0;
            b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
            b.Transition.StateAfter  = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
            barriers.push_back(b);

            D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
            srvDesc.Format                    = dec.format;
            srvDesc.ViewDimension             = D3D12_SRV_DIMENSION_TEXTURE2D;
            srvDesc.Shader4ComponentMapping   = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            srvDesc.Texture2D.MipLevels       = 1;
            g_dev->CreateShaderResourceView(tex, &srvDesc, g_slots[slotIdx].cpu);

            CacheSlot& slot = g_slots[slotIdx];
            slot.occupied      = true;
            slot.key           = dec.key;
            slot.tex           = tex;
            slot.lastUsedFrame = g_frameIdx;
            slot.lastUsedFence = nextSubmitFence;

            KeyEntry& ke = g_cache[dec.key];
            ke.state = KeyState::Ready;
            ke.slot  = slotIdx;
            ke.texId = static_cast<ImTextureID>(slot.gpu.ptr);
            {
                std::lock_guard<std::mutex> lk(g_workMu);
                g_queuedKeys.erase(dec.key);
                g_lastReqFrame.erase(dec.key);
            }

            if (fallback)
                g_retired.push_back(RetiredRes{ fallback, nextSubmitFence });
        }

        if (!barriers.empty())
            cmdList->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    }

    ImTextureID IconsGet(uint32_t itemKey)
    {
        if (!itemKey || g_slots.empty()) return 0;

        auto it = g_cache.find(itemKey);
        if (it != g_cache.end())
        {
            if (it->second.state == KeyState::Ready && it->second.slot >= 0)
            {
                CacheSlot& slot = g_slots[it->second.slot];
                slot.lastUsedFrame = g_frameIdx;
                slot.lastUsedFence = g_curSubmitFence;
                return it->second.texId;
            }
            if (it->second.state == KeyState::Pending)
            {
                std::lock_guard<std::mutex> lk(g_workMu);
                g_lastReqFrame[itemKey] = g_frameIdx;
            }
            return 0;
        }

        if (!g_indexReady.load(std::memory_order_acquire))
            return 0;

        {
            std::lock_guard<std::mutex> lk(g_workMu);
            g_lastReqFrame[itemKey] = g_frameIdx;
            if (g_queuedKeys.insert(itemKey).second)
            {
                if (g_reqQueue.size() >= 2048)
                {
                    // Drop stalest front request so visible items always enter.
                    const ReqItem stale = g_reqQueue.front();
                    g_reqQueue.pop_front();
                    g_queuedKeys.erase(stale.key);
                    g_lastReqFrame.erase(stale.key);
                    g_cache.erase(stale.key);
                }
                KeyEntry ke;
                ke.state = KeyState::Pending;
                g_cache.emplace(itemKey, ke);
                g_reqQueue.push_back(ReqItem{ itemKey, g_frameIdx });
                g_workCv.notify_one();
            }
        }
        return 0;
    }

    int IconsMappedCount()
    {
        return g_mappedCount.load(std::memory_order_acquire);
    }
}
