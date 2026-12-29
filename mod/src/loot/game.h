#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include "compat_resolve.h"
#include <cstring>

#include "bucketcap.h"
#include "compat_resolve.h"

// What the loot engine knows about the running game: resolved functions and
// globals, the actor manager, entity accessors, the player's inventory, and
// the item and gimmick name tables. Everything reads through mem.h guards.
namespace ml::game
{
    struct Vec3 { float x = 0, y = 0, z = 0; };

    struct SigResult
    {
        const char* name;
        uintptr_t   addr;   // 0 when unresolved
        size_t      hits;
        bool        required;
    };

    struct Fns
    {
        uintptr_t tlsInit = 0, descLookup = 0, allocEvent = 0, enqueue = 0;
        uintptr_t moveUpdate = 0;    // primary game-thread pump
        uintptr_t areaSweepHit = 0;  // fallback pump (hook at the match itself)
        uintptr_t ownCheck = 0, armFn = 0;
        uintptr_t stateDriver = 0;   // gimmick transition driver, used to break veins
        uintptr_t invHolder = 0;     // GetInventoryHolder(actor), called on the game thread
        uintptr_t initBuckets = 0;   // InitBuckets(holder, ...), in .sxdata
        uintptr_t applyInvExpand = 0;// ApplyInventoryExpand(bucket, outErr, delta)
        uintptr_t setInvExpand = 0;  // SetInventoryExpand(holder, outErr, type, expand)
        uintptr_t serverExpandInvItem = 0;  // ServerExpandInvItem(holder, outErr, ...)
        uintptr_t serverApplyExpandMem = 0; // ServerApplyExpandMem(holder, outErr, ...)
        uintptr_t holderExpandInv = 0;      // HolderExpandInv(holder, outErr, ...)
        uintptr_t holderExpandSlotNoLock = 0; // HolderExpandSlotNoLock(holder, outErr, invType, delta), in .text
        uintptr_t checkInvMaxSlotCount = 0; // CheckInventoryMaxSlotCount [420](condNode, execCtx)
        uintptr_t getActorBucketCap = 0;    // GetActorBucketCap(actor, invType) -> uint16_t cap, in .text
        uintptr_t vendorExpandPrecheckRet = 0; // Return address (+0x0D) of vendor BuyFromShop pre-check call
        uintptr_t getInvInfo = 0;           // GetInvInfo(invTypeTable, bucketType) -> InventoryInfo*
        uintptr_t sendPin = 0;       // SendCreatePinReq(owner, 0, &key, &pos3, &shape, &icon, &isTrace)
        uintptr_t sendDest = 0;      // SendCreateOrChangeSelfDestinationReq(owner, 0, &pos3, &enable)
        uintptr_t setNavDest = 0;    // SetWorldMapNavigationTarget(nullptr, &destDesc, &pos3)
        uintptr_t clientMoveToOtherInv = 0;   // ClientMoveToOtherInventory(invCtrl, &err, dstKey, fromBucketType, fromSlot, dstSlot)
        uintptr_t clientMoveFromOtherInv = 0; // ClientMoveFromOtherInventory(invCtrl, &err, srcKey, fromSlot, toBucketType, toSlot)
        uintptr_t clientMoveBucketItem = 0;   // ClientMoveBucketItem(invHolder, &err, fromEid, toEid, itemKey, subKey, count, srcBucketType, slotIdx, ruleIdx)
        uintptr_t bucketMoveTableGlobal = 0;  // BucketMoveTable global pointer
        uintptr_t getBucketMoveEntry = 0;     // BucketMoveEntry lookup by bucket index
        uintptr_t descMask = 0, queue = 0;                  // globals
        uintptr_t itemTableGlobal = 0, gimmickTableGlobal = 0, characterTableGlobal = 0, knowledgeTableGlobal = 0;
        uintptr_t userManagerGlobal = 0;                    // UserManager singleton global (HorseStable chain)
        uintptr_t controlGlobal = 0;                        // see ControlledActor
        unsigned  ctlController = 0, ctlActor = 0;
        uintptr_t sceneMgrGlobal = 0;                       // see CameraYawRad
        unsigned  sceneArrOff = 0x78, viewCamOff = 0x10, camDirXOff = 0x50, camDirZOff = 0x70;
    };

    // Snapshot of the game's world-map root. The object pointer stays private
    // to the game-thread hooks; other threads only read this copied state.
    struct WorldMapSnapshot
    {
        bool known = false, open = false;
        uintptr_t root = 0;
        uint64_t hits = 0;
        uint8_t b30 = 0, b34 = 0, b35 = 0;
        uint32_t b54 = 0;
        int32_t stateB5C = 0;
        float zoom = 0.0f, targetZoom = 0.0f;
        float mapSpan = 0.0f, mapOriginX = 0.0f, mapOriginZ = 0.0f;
    };
    void ObserveWorldMap(uintptr_t root);  // game thread, while the root is live
    void ForgetWorldMap(uintptr_t root);   // scalar deleting destructor
    void ClearWorldMapSnapshot();
    WorldMapSnapshot ReadWorldMapSnapshot();

    // --- Personal Storage (UIGamePlayControlRootWarehouse2) & transfer -----
    struct StorageSnapshot
    {
        bool      known = false;
        bool      open = false;          // Warehouse2 panel is currently visible & active
        bool      personalOpen = false;  // Specifically Personal Storage ("Armazém Pessoal" / WareHouse)
        uintptr_t root = 0;
        uint16_t  invKey = 0xFFFF;
        uint8_t   mode409 = 0xFF;
        uint8_t   active401 = 0;
        uint8_t   visibleB9 = 0;
        uint8_t   openBA = 0;
        uint8_t   visibleBD = 0;
        uint8_t   hiddenBE = 0;
        uint8_t   init3FE = 0;
        bool      lifecycleOpen = false;
        bool      bucketMode = false;
        uint16_t  storageBucketType = 0xFFFF;
        uint32_t  storageBucketIdx = UINT32_MAX;
        uint64_t  dstUniqueKey = 0xFFFFFFFFFFFFFFFFull;
        uint64_t  hits = 0;
    };
    inline bool IsWarehouseVisibleNow(bool lifecycleOpen, bool sawLifecycle, uint8_t visB9,
                                      uint8_t visBD, uint8_t hiddenBE)
    {
        if (hiddenBE != 0) return false;
        if (sawLifecycle)
            return lifecycleOpen && (visBD != 0 || visB9 != 0);
        return (visBD != 0) && (visB9 != 0);
    }
    void ObserveWarehouse(uintptr_t root, uintptr_t expectedVt);
    void NotifyWarehouseLifecycle(uintptr_t root, bool open);
    void ForgetWarehouse(uintptr_t root);
    void RefreshWarehouseFromGameThread();
    void ClearStorageSnapshot();
    StorageSnapshot ReadStorageSnapshot();
    void SetWarehouse2Offsets(const compat::Wh2Offsets& off);
    bool Warehouse2OffsetsValid();
    unsigned BucketMoveRuleStride();
    uint16_t PersonalStorageInvKey();
    uint16_t PersonalStorageBucketType(uint32_t* bucketIndexOut = nullptr);
    uint16_t BagBucketType();
    ml::loot::BucketCapPolicy ResolveBucketCapPolicy();
    bool IsSlotLocked(uintptr_t slotAddr);
    uintptr_t FindStorageContainerByKey(uint64_t dstUniqueKey);
    bool CallMovePersonalStorageItem(uint16_t slotIdx, int64_t count, uint16_t itemTypeId,
                                     uint16_t subKey, bool toChest, uint32_t* errOut);
    bool CallMoveToOtherInventory(uint64_t dstUniqueKey, uint16_t fromBucketType,
                                  uint16_t fromSlotIdx, uint16_t dstSlotIdx, uint32_t* errOut);
    bool CallMoveFromOtherInventory(uint64_t srcUniqueKey, uint16_t fromSlotIdx,
                                    uint16_t toBucketType, uint16_t toSlotIdx, uint32_t* errOut);

    // The game hashes gimmick state and event names with Jenkins lookup3
    // (hashlittle), seeded length + 0xDEBA1DCD, over the LOWERCASE name. The
    // routine is at RVA 0x12D5630 in build 2.01.00, but there is no reason to
    // call it: reimplementing it means the mod names what it wants in source
    // ("onbreak") instead of carrying a magic number that says nothing.
    // Verified against ids captured live: wait 0x866C7489, gimmickon
    // 0x150B14D0, break 0x353C1CAD, onbreak 0xFD8F7D2C.
    uint32_t NameId(const char* lowercaseName);
    // Gimmick component fields that moved with the build; set by ResolveAll.
    unsigned GimGatherOff();
    unsigned GimStateOff();
    unsigned GimTrigOff();
    unsigned GimLockedOff();

    // Runs every pattern scan (seconds; call from a worker thread). Returns
    // true when the required set resolved: event functions, both globals and
    // at least one pump.
    bool ResolveAll();
    const Fns& F();
    int SigCount();
    const SigResult& Sig(int i);
    bool RequiredOk();

    // --- actor manager ------------------------------------------------------
    // The one ClientActorManager, found by RTTI class name and then by the
    // global that points at it. 0 until the world exists; retries every 3 s.
    // A unique match for a pattern that starts at a function entry, found
    // under another mod's jump over that entry when it is not found plain.
    uintptr_t FindEntry(const char* pattern, size_t* hits);
    uintptr_t ActorManager();
    // The actor the game's controller is driving, by the chain Crimson Route
    // uses: services global, +0x10, the controller, its actor. Read without
    // calling the accessor, every hop guarded. 0 when any hop is missing.
    uintptr_t ControlledActor();
    bool ActorManagerFound();
    // Address of the global the manager pointer is read from, for the log.
    uintptr_t ActorManagerSlot();

    // --- entities -----------------------------------------------------------
    inline constexpr uint8_t kTagPlayer = 0xA0;
    inline constexpr uint8_t kTagWorld  = 0xB0;
    // The holder of the bag an actor uses, as the game's own GetInventoryHolder
    // last answered for it on the game thread, or the actor's own holder when
    // there is no answer for that actor yet. Every inventory read goes through
    // this. RefreshHolder is the game-thread half and must only run there.
    uintptr_t Holder(uintptr_t actor);
    void      RefreshHolder(uintptr_t actor);
    // Drops the cached answer. It is a raw game pointer, so it goes in the
    // world-change purge with the others.
    void      ForgetHolder();
    // The holder the last InventoryRefresh read from, 0 when it read nothing.
    // A change means every sample taken before it was of a different bag.
    uintptr_t LastInventoryHolder();

    bool     Eid(uintptr_t e, uint32_t* out);
    uint32_t Route(uintptr_t e);
    uint8_t  TypeTag(uintptr_t e);              // 0xFF when unreadable; 6 item, 7 plant/ore
    uintptr_t Comps(uintptr_t e);               // component slot array
    uintptr_t CompByClass(uintptr_t comps, const char* cls); // RTTI name contains cls
    uintptr_t GimmickVtable();                  // cached ClientGimmickActorComponent vtable (0 if unknown)
    bool      IsGimmickComponent(uintptr_t comp); // SEH-safe RTTI + stripped-RTTI vtable check
    uint8_t  Cat2(uintptr_t e);                 // status category byte; 0x11 worn item, 0 when unreadable
    uintptr_t Transform(uintptr_t comps);
    bool     WorldPos(uintptr_t e, Vec3* out);  // parent-relative position in scan frame
    inline float WrapAnglePi(float a)
    {
        if (!std::isfinite(a)) return 0.0f;
        constexpr float kPi    = 3.14159265358979323846f;
        constexpr float kTwoPi = 6.28318530717958647692f;
        a = std::fmod(a, kTwoPi);
        if (a >  kPi) a -= kTwoPi;
        if (a < -kPi) a += kTwoPi;
        return a;
    }

    // Hamilton quaternion product matching BlackSpace's Transform composer:
    // worldQuat = parentQuat * localQuat.
    inline void MultiplyQuat(const float parent[4], const float local[4], float out[4])
    {
        const double px = parent[0], py = parent[1], pz = parent[2], pw = parent[3];
        const double lx = local[0],  ly = local[1],  lz = local[2],  lw = local[3];
        out[0] = static_cast<float>(pw * lx + px * lw + py * lz - pz * ly);
        out[1] = static_cast<float>(pw * ly - px * lz + py * lw + pz * lx);
        out[2] = static_cast<float>(pw * lz + px * ly - py * lx + pz * lw);
        out[3] = static_cast<float>(pw * lw - px * lx - py * ly - pz * lz);
    }

    // Extracts horizontal heading (Yaw, radians clockwise from +Z / North)
    // from an active camera/view horizontal direction vector (fx, fz).
    inline bool CameraVecToYawRad(float fx, float fz, float* yawOut)
    {
        if (!yawOut || !std::isfinite(fx) || !std::isfinite(fz)) return false;
        const double lenSq = double(fx) * fx + double(fz) * fz;
        if (!std::isfinite(lenSq) || lenSq < 1e-8) return false;
        *yawOut = static_cast<float>(std::atan2(double(fx), double(fz)));
        return std::isfinite(*yawOut);
    }

    // Relative bearing from (playerX, playerZ) to (targetX, targetZ) with respect
    // to headingYawRad, wrapped to [-pi, +pi].
    // 0 = straight ahead (12h), +pi/2 = right (3h), -pi/2 = left (9h), +-pi = behind (6h).
    inline float RelativeBearingRad(float playerX, float playerZ, float targetX, float targetZ, float headingYawRad)
    {
        const float dx = targetX - playerX;
        const float dz = targetZ - playerZ;
        if (!std::isfinite(dx) || !std::isfinite(dz) || (dx * dx + dz * dz) < 1e-10f) return 0.0f;
        const float targetBearing = static_cast<float>(std::atan2(double(dx), double(dz)));
        return WrapAnglePi(targetBearing - headingYawRad);
    }

    // Active third-person gameplay camera Yaw (radians clockwise from +Z / North).
    bool CameraYawRad(float* yawOut);

    // Extracts horizontal heading (Yaw, radians clockwise from +Z / North)
    // from a transform quaternion (qx, qy, qz, qw). Returns false if
    // non-finite or norm^2 is outside [0.25, 2.25].
    inline bool QuaternionToYawRad(float qx, float qy, float qz, float qw, float* yawOut)
    {
        if (!yawOut) return false;
        if (!std::isfinite(qx) || !std::isfinite(qy) || !std::isfinite(qz) || !std::isfinite(qw))
            return false;
        const double qNormSq = double(qx) * qx + double(qy) * qy + double(qz) * qz + double(qw) * qw;
        if (!std::isfinite(qNormSq) || qNormSq < 0.25 || qNormSq > 2.25)
            return false;
        const double inv = 1.0 / std::sqrt(qNormSq);
        const double x = double(qx) * inv, y = double(qy) * inv, z = double(qz) * inv, w = double(qw) * inv;
        // Rotate North (+Z) by normalized quaternion onto the horizontal XZ plane.
        const double fx = 2.0 * (w * y + x * z);
        const double fz = 1.0 - 2.0 * (x * x + y * y);
        if (!std::isfinite(fx) || !std::isfinite(fz) || (fx * fx + fz * fz) < 1e-8)
        {
            *yawOut = 0.0f;
            return true;
        }
        *yawOut = static_cast<float>(std::atan2(fx, fz));
        return true;
    }

    // Full global world coordinates reconstructed from the 0x48-byte TransformSync
    // block at tf + 0xB4..0xFC (local + 1000m sector, parent scale/quat, parent pos + sector).
    // Optionally extracts horizontal Yaw (radians clockwise from +Z / North) from the quaternion.
    inline bool TransformSyncWorldPosFromBytes(const uint8_t* buf, Vec3* out, float* yawRadOut = nullptr)
    {
        if (!buf || !out) return false;
        float l[3] = {}, sc[3] = {}, q[4] = {}, p[3] = {};
        int16_t sx = 0, sz = 0, psx = 0, psz = 0;
        std::memcpy(l,   buf + 0x00, 12);
        std::memcpy(&sx, buf + 0x0C, 2);
        std::memcpy(&sz, buf + 0x0E, 2);
        std::memcpy(sc,  buf + 0x1C, 12);
        std::memcpy(q,   buf + 0x28, 16);
        std::memcpy(p,   buf + 0x38, 12);
        std::memcpy(&psx, buf + 0x44, 2);
        std::memcpy(&psz, buf + 0x46, 2);

        const float* all[] = { &l[0], &l[1], &l[2], &sc[0], &sc[1], &sc[2], &q[0], &q[1], &q[2], &q[3], &p[0], &p[1], &p[2] };
        for (const float* f : all)
            if (!std::isfinite(*f)) return false;

        const double qNormSq = double(q[0]) * q[0] + double(q[1]) * q[1] + double(q[2]) * q[2] + double(q[3]) * q[3];
        if (!std::isfinite(qNormSq) || qNormSq < 0.25 || qNormSq > 2.25) return false;

        const double vx = (double(l[0]) + double(sx) * 1000.0) * double(sc[0]);
        const double vy =  double(l[1]) * double(sc[1]);
        const double vz = (double(l[2]) + double(sz) * 1000.0) * double(sc[2]);

        const double qx = q[0], qy = q[1], qz = q[2], qw = q[3];
        const double tx = 2.0 * (qy * vz - qz * vy);
        const double ty = 2.0 * (qz * vx - qx * vz);
        const double tz = 2.0 * (qx * vy - qy * vx);

        const double wx = vx + qw * tx + (qy * tz - qz * ty) + double(psx) * 1000.0 + double(p[0]);
        const double wy = vy + qw * ty + (qz * tx - qx * tz) + double(p[1]);
        const double wz = vz + qw * tz + (qx * ty - qy * tx) + double(psz) * 1000.0 + double(p[2]);
        if (!std::isfinite(wx) || !std::isfinite(wy) || !std::isfinite(wz)) return false;
        if (std::fabs(wx) < 1.0 && std::fabs(wy) < 1.0 && std::fabs(wz) < 1.0) return false;

        out->x = static_cast<float>(wx);
        out->y = static_cast<float>(wy);
        out->z = static_cast<float>(wz);
        if (yawRadOut) QuaternionToYawRad(q[0], q[1], q[2], q[3], yawRadOut);
        return true;
    }

    // Full 0x58-byte Transform block from tf + 0xA4..0xFC:
    //   +0x00..+0x0F: local rotation quaternion (tf + 0xA4)
    //   +0x10..+0x57: TransformSync block (tf + 0xB4..0xFC)
    // Computes world position and world Yaw = Yaw(parentQuat * localQuat).
    inline bool TransformSyncWorldPosAndYawFromBytes(const uint8_t* buf58, Vec3* out, float* yawRadOut = nullptr)
    {
        if (!buf58 || !TransformSyncWorldPosFromBytes(buf58 + 0x10, out, nullptr)) return false;
        if (yawRadOut)
        {
            float lq[4] = {}, pq[4] = {}, wq[4] = {};
            std::memcpy(lq, buf58 + 0x00, 16);
            std::memcpy(pq, buf58 + 0x10 + 0x28, 16);
            float tmpYaw = 0.0f;
            if (QuaternionToYawRad(lq[0], lq[1], lq[2], lq[3], &tmpYaw))
            {
                MultiplyQuat(pq, lq, wq);
                if (!QuaternionToYawRad(wq[0], wq[1], wq[2], wq[3], yawRadOut))
                    QuaternionToYawRad(pq[0], pq[1], pq[2], pq[3], yawRadOut);
            }
            else
            {
                QuaternionToYawRad(pq[0], pq[1], pq[2], pq[3], yawRadOut);
            }
        }
        return true;
    }
    bool     TransformSyncWorldPos(uintptr_t e, Vec3* out, float* yawRadOut = nullptr);
    uint32_t ParentEid(uintptr_t e);            // 0 when none

    // --- inventory ----------------------------------------------------------
    void InventoryRefresh(uintptr_t player, bool force);
    void InventoryReset();
    bool InventoryReady();
    bool InventoryHas(uint32_t instanceId);
    struct InvEntry { uint32_t iid; uint16_t tid; int bucket, slot; long long count; uintptr_t addr; };
    // A fresh walk, every bucket. holderOut, when given, is the holder this
    // walk read, from the same lookup, so a caller never labels a sample with
    // a holder looked up separately and published over in between.
    int  InventoryEntries(uintptr_t player, InvEntry* out, int max, uintptr_t* holderOut = nullptr);
    // The same walk over a holder given outright, for the server side's own
    // holder, which is a different object from the client's. DROP.md.
    int  HolderEntries(uintptr_t holder, InvEntry* out, int max);
    // GetInventoryHolder called now, on this thread. The answer depends on
    // the thread: the server thread gets the server's holder.
    uintptr_t HolderNow(uintptr_t actor);
    // Issue #32 probe. Every inventory on the holder with the u16 at +0x10
    // that the delete matches its key's type against.
    struct BucketInfo { uintptr_t addr; uint16_t type, slotN, capC, used, cap; uint32_t exclN; };
    int  InventoryBuckets(uintptr_t player, BucketInfo* out, int max);
    int  HolderBuckets(uintptr_t holder, BucketInfo* out, int max);
    // The inventory-type table, found among the static tables by its first
    // two row keys, Money and Character: rows by index, and the key a payload
    // carries turned into the row the buckets name (0xFFFF on a miss).
    struct InvTypeRow { uint16_t id, idx; char name[40]; };
    int      InvTypeRows(InvTypeRow* out, int max, uint32_t* countOut);
    uint16_t InvTypeLookup(uint16_t key);
    int      InvTypeKeysFor(uint16_t value, uint16_t* out, int max);   // the key of the type at row `value`
    // Looks up InventoryInfo+0x0E (baseSlots) and +0x12 (vanilla maxCap) for
    // `bucketType` via InvTypeTable (and GetInvInfo fallback if lazy-unloaded).
    bool     LookupInvInfoCaps(uint16_t bucketType, uint16_t* outBaseSlots, uint16_t* outMaxCap);
    int  InventoryCount();
    // Slots across every bucket the reader can see, 0 when it cannot tell.
    int  InventoryCapacity();
    // How full the carried bag is. False when the fields do not read sanely,
    // in which case there is nothing to report and the behaviour check is all
    // there is.
    bool BagSlots(int* used, int* cap);
    // Samples the inventory holder. This is how the two fields above were
    // found; keep it for doing the same again after a game patch.
    void DumpInventoryShape(uintptr_t me, bool bagFull);
    // Quantity per item type id across every storage, sorted by type. Returns
    // the number of entries copied.
    int  InventoryTypes(uint16_t* types, long long* qty, int max);
    // The same, counted in the carried bag alone. -1 when the last refresh could
    // not read the bag.
    int  BagTypes(uint16_t* types, long long* qty, int max);
    // How many of one item type the carried bag held at the last refresh, -1
    // when that refresh could not read the bag.
    long long BagCount(uint16_t type);

    // --- tables -------------------------------------------------------------
    // Probes the live iteminfo table against our item database to learn the
    // def-array offset and whether the runtime type id is our row index.
    // State: 0 not probed, 1 rows verified, 2 names readable but rows differ,
    // -1 unavailable. Call after ItemDb::Load and once the game has loaded.
    int  ProbeItemTable();
    void RefreshItemTable();
    int  ItemTableState();
    // True when the game builds table rows lazily (exe 1.0.0.3663 on), so a
    // missing key can mean a row not built yet rather than a nameless item.
    bool ItemTableLazy();
    // True when the static tables use the exe 1.0.0.3840 layout. Known once
    // ResolveAll has run.
    bool Tables3840();
    uint32_t ItemTableCount();
    bool ItemKeyForType(uint16_t typeId, char* out, size_t n);
    bool GimmickKeyForType(uint16_t typeId, char* out, size_t n);
    bool NodeName(uintptr_t gimmickComp, char* out, size_t n);
    // The path of the prefab the node was placed from, e.g.
    // ".../collect/socket/gimmick_socket_collection_peony_01.prefab".
    bool NodePrefab(uintptr_t gimmickComp, char* out, size_t n);

    // Every static table in the image, found by the shared index prologue.
    // `name` is the table's own name string when one is reachable from the
    // resolver, otherwise empty. Scanned once and cached.
    struct TableRef { uintptr_t global; uint32_t count; char name[32]; };
    int  EnumTables(const TableRef** out);
    // Reads the string key of one row, trying both def-array offsets.
    bool KeyInTable(uintptr_t global, uint32_t row, char* out, size_t n);
    // Registers the interactioninfo table global found via HasInteraction's
    // vtable when InteractionInfoManager RTTI is stripped (v2.07.03).
    void SetInteractionTableGlobal(uintptr_t global);
    // The row of the named table whose string key is `key`, or -1 when the
    // table is not among EnumTables or no row carries that key.
    int  RowByKey(const char* table, const char* key);
    // The characterinfo table, resolved once. Several static tables carry that
    // name and only one is the real one, so this takes the largest: the real
    // one has 7250 rows and the impostor that cost a probe round has four.
    // Returns 0 when it cannot be found.
    uintptr_t CharacterInfoTable(uint32_t* rowsOut);
    // The UserManager singleton global (resolved dynamically via the
    // UIGamePlayControlRootHorseStable vtable chain, cached in offsets_cache).
    // Returns 0 (fail-closed) when unresolved.
    uintptr_t UserManagerGlobal();
    // The knowledgeInfo table global (resolved dynamically via the
    // "knowledgeInfo" lea r8 -> vtable slot 4 -> slot 2/3 chain, cached in
    // offsets_cache). Returns 0 (fail-closed) when unresolved.
    uintptr_t KnowledgeTableGlobal();
    // Dynamically resolved PlayerData/FriendlyManager/FieldManager layout for
    // read-only Bonds Phase 2 live sync. Both flags default to false (fail-closed).
    const compat::BondsLiveLayout& BondsLayout();
}
