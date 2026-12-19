#include <fstream>
#include "Raknet.hpp"

#include <Roblox/Hyperion/TaskScheduler/TaskScheduler.hpp>
#include <Roblox/Shared/Shared.hpp>
#include <Roblox/Update/Offsets.hpp>

#include <lstate.h>
#include <lualib.h>
#include <Windows.h>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <atomic>


namespace Raknet
{
    bool NetReader::read(void* out, uint32_t len)
    {
        if (pos + len > n) return false;
        memcpy(out, d + pos, len);
        pos += len;
        return true;
    }

    bool NetReader::u8(uint8_t& v) { return read(&v, 1); }
    bool NetReader::u16(uint16_t& v) { return read(&v, 2); }
    bool NetReader::u32(uint32_t& v) { return read(&v, 4); }

    bool NetReader::varint(uint32_t& v)
    {
        v = 0;
        uint32_t shift = 0;
        for (int i = 0; i < 10; i++)
        {
            uint8_t b;
            if (!u8(b)) return false;
            v |= (uint32_t)(b & 0x7F) << shift;
            if (!(b & 0x80)) return true;
            shift += 7;
        }
        return false;
    }

    const char* ItemTypeName(uint8_t id)
    {
        switch ((ItemType)id)
        {
        case ItemTypeEnd: return ("End");
        case ItemTypeDelete: return ("Delete");
        case ItemTypeNew: return ("New");
        case ItemTypeChangeProperty: return ("ChangeProperty");
        case ItemTypeMarker: return ("Marker");
        case ItemTypePing: return ("Ping");
        case ItemTypePingBack: return ("PingBack");
        case ItemTypeEventInvocation: return ("EventInvocation");
        case ItemTypeRequestCharacter: return ("RequestCharacter");
        case ItemTypeRocky: return ("Rocky");
        case ItemTypeCFrameAcknowledgement: return ("CFrameAck");
        case ItemTypeJoinData: return ("JoinData");
        case ItemTypeUpdateClientQuota: return ("UpdateClientQuota");
        case ItemTypeStreamData: return ("StreamData");
        case ItemTypeRegionRemoval: return ("RegionRemoval");
        case ItemTypeInstanceRemoval: return ("InstanceRemoval");
        case ItemTypeTag: return ("Tag");
        case ItemTypeStats: return ("Stats");
        case ItemTypeHash: return ("Hash");
        case ItemTypeResolveDeferredTree: return ("ResolveDeferredTree");
        case ItemTypeStreamDataInfo: return ("StreamDataInfo");
        case ItemTypeChangeAttribute: return ("ChangeAttribute");
        case ItemTypeJoinDataV2: return ("JoinDataV2");
        case ItemTypeStreamTerrain: return ("StreamTerrain");
        case ItemTypeStreamPrefetchInfo: return ("StreamPrefetchInfo");
        case ItemClientQoutaStreamUpdate: return ("ClientQuotaStreamUpdate");
        case ItemClientQos: return ("ClientQos");
        case ItemDeferredSharedString: return ("DeferredSharedString");
        case ItemTypeISRTimestamp: return ("ISRTimestamp");
        case ItemStreamPinData: return ("StreamPinData");
        default: return ("Unknown");
        }
    }

    std::string DecodeReplicationItem(const uint8_t* b, uint32_t n)
    {
        if (n < 2)
            return ItemTypeName(0);

        NetReader r{ b + 2, n - 2, 0 };
        char buf[256];

        switch ((ItemType)b[1])
        {
        case ItemTypeDelete:
        {
            uint32_t id = 0;
            if (r.varint(id)) { sprintf_s(buf, ("Delete obj=0x%X"), id); return buf; }
            break;
        }
        case ItemTypeMarker:
        {
            uint32_t ts = 0;
            if (r.u32(ts)) { sprintf_s(buf, ("Marker ts=%u"), ts); return buf; }
            break;
        }
        case ItemTypePing:
        case ItemTypePingBack:
        {
            uint8_t flag;
            uint64_t d;
            uint32_t first;
            if (r.u8(flag) && r.read(&d, 8) && r.u32(first)) { sprintf_s(buf, ("Ping flag=%u value=%llu"), flag, d); return buf; }
            break;
        }
        case ItemTypeEventInvocation:
        {
            uint32_t obj = 0, extra = 0;
            uint16_t ev = 0;
            if (r.varint(obj) && r.u32(extra) && r.u16(ev))
            {
                sprintf_s(buf, ("EventInvocation obj=0x%X ev=0x%X (%d args left=%u)"), obj, ev, ev, (uint32_t)(r.n - r.pos));
                return buf;
            }
            break;
        }
        case ItemTypeISRTimestamp:
        {
            uint32_t ts = 0;
            if (r.u32(ts)) { sprintf_s(buf, ("ISRTimestamp ts=%u"), ts); return buf; }
            break;
        }
        default:
            break;
        }
        return ItemTypeName(b[1]);
    }

    void RecordPacket(uint8_t id, uint8_t itemId, uint32_t bitsUsed, PacketPriority priority, PacketReliability reliability, char channel, uint32_t size, const uint8_t* bytes, bool broadcast, uint32_t forceReceipt)
    {
        PacketLogEntry e;
        e.seq = ++packetSeq;
        e.id = id;
        e.itemId = itemId;
        e.priority = priority;
        e.reliability = reliability;
        e.channel = channel;
        e.size = size;
        e.bitsUsed = bitsUsed;
        e.broadcast = broadcast;
        e.forceReceipt = forceReceipt;
        e.blocked = false;
        e.truncated = size > MaxStoredPacketBytes;
        e.bytes.assign(bytes, bytes + (std::min)((size_t)size, MaxStoredPacketBytes));
        e.summary = (id == 0x83 && size >= 2) ? DecodeReplicationItem(bytes, size) : ("");

        std::lock_guard<std::mutex> lock(logMutex);
        packetLog.push_back(std::move(e));
        if (packetLog.size() > MaxPacketLogEntries)
            packetLog.erase(packetLog.begin());
    }

    std::vector<PacketLogEntry> SnapshotLog()
    {
        std::lock_guard<std::mutex> lock(logMutex);
        return packetLog;
    }

    void ClearLog()
    {
        std::lock_guard<std::mutex> lock(logMutex);
        packetLog.clear();
    }

    void MarkLastPacketBlocked()
    {
        OutputDebugStringA(("[Raknet] packet blocked by callback"));
        std::lock_guard<std::mutex> lock(logMutex);
        if (!packetLog.empty())
            packetLog.back().blocked = true;
    }

    struct HookCapture {
        bool armed = false;
        bool blocked = false;
        bool replaced = false;
        uint32_t origSize = 0;
        uint32_t origPid = 0;
        std::vector<uint8_t> origBytes;
        std::vector<uint8_t> newBytes;
    };
    static thread_local HookCapture g_capture;

    struct ReplayRule {
        bool active = false;
        bool block = false;
        bool fullReplace = false;
        int ownerRef = -1; // hook that built this rule; only it may retire it
        std::vector<uint8_t> full;
        std::vector<std::pair<uint32_t, uint8_t>> patch;
        ULONGLONG updatedTick = 0;
    };
    static std::mutex g_ruleMutex;
    static ReplayRule g_rules[256];

    static std::atomic<uint64_t> g_statSendsSeen{ 0 };
    static std::atomic<uint64_t> g_statRakPeerSends{ 0 };
    static std::atomic<uint64_t> g_statRbxConnSends{ 0 };
    static std::atomic<uint64_t> g_statConnsHooked{ 0 };
    static std::atomic<uint64_t> g_statHooksRun{ 0 };
    static std::atomic<uint64_t> g_statRulesBuilt{ 0 };
    static std::atomic<uint64_t> g_statReplayApplied{ 0 };
    static std::atomic<uint64_t> g_statBlocked{ 0 };
    static std::atomic<int> g_statLastRulePid{ -1 };
    static std::atomic<uint64_t> g_statPerIdSeen[256];
    static std::atomic<uint64_t> g_statPerIdReplay[256];

    static int readonly_setdata(lua_State* L)
    {
        if (!g_capture.armed) return 0;
        int idx = 1;
        if (lua_istable(L, 1) && !lua_isnone(L, 2)) idx = 2;

        const uint8_t* src = nullptr;
        size_t n = 0;
        if (lua_isbuffer(L, idx)) {
            src = (const uint8_t*)lua_tobuffer(L, idx, &n);
        } else if (lua_type(L, idx) == LUA_TSTRING) {
            src = (const uint8_t*)lua_tolstring(L, idx, &n);
        } else if (lua_istable(L, idx)) {
            int len = (int)lua_objlen(L, idx);
            g_capture.newBytes.resize(len);
            for (int i = 0; i < len; i++) {
                lua_rawgeti(L, idx, i + 1);
                g_capture.newBytes[i] = (uint8_t)lua_tointeger(L, -1);
                lua_pop(L, 1);
            }
            g_capture.replaced = true;
            return 0;
        } else {
            luaL_typeerror(L, idx, "buffer, table or string");
            return 0;
        }
        g_capture.newBytes.assign(src, src + n);
        g_capture.replaced = true;
        return 0;
    }

    static int readonly_block(lua_State*)
    {
        if (g_capture.armed) g_capture.blocked = true;
        return 0;
    }

    static bool ApplyReplayRule(int pid, uint8_t* bytes, uint32_t size,
                                std::vector<uint8_t>& outBytes, bool& outReplaced)
    {
        if (pid < 0 || pid > 255) return false;
        std::lock_guard<std::mutex> lk(g_ruleMutex);
        ReplayRule& r = g_rules[pid];
        if (!r.active) return false;
        if (r.block) {
            g_statBlocked.fetch_add(1, std::memory_order_relaxed);
            g_statPerIdReplay[pid].fetch_add(1, std::memory_order_relaxed);
            return true;
        }
        if (r.fullReplace) {
            if (r.full.size() == size) {
                memcpy(bytes, r.full.data(), size);
            } else {
                outBytes = r.full;
                outReplaced = true;
            }
            g_statReplayApplied.fetch_add(1, std::memory_order_relaxed);
            g_statPerIdReplay[pid].fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        for (const auto& kv : r.patch) {
            if (kv.first < size) bytes[kv.first] = kv.second;
        }
        g_statReplayApplied.fetch_add(1, std::memory_order_relaxed);
        g_statPerIdReplay[pid].fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    void pushPacketUserdata(lua_State* L, uint8_t* bytes, uint32_t size,
                            PacketPriority priority, PacketReliability reliability, char orderingChannel,
                            bool isSend)
    {
        lua_newtable(L);

        lua_pushinteger(L, (int)size);
        lua_setfield(L, -2, ("Size"));

        lua_pushinteger(L, (int)priority);
        lua_setfield(L, -2, ("Priority"));

        lua_pushinteger(L, (int)reliability);
        lua_setfield(L, -2, ("Reliability"));

        lua_pushinteger(L, (int)(unsigned char)orderingChannel);
        lua_setfield(L, -2, ("OrderingChannel"));

        if (size >= 1) {
            lua_pushinteger(L, (int)bytes[0]);
            lua_setfield(L, -2, ("Id"));

            lua_pushinteger(L, (int)bytes[0]);
            lua_setfield(L, -2, ("PacketId"));
        }

        if (size >= 2) {
            lua_pushinteger(L, (int)bytes[1]);
            lua_setfield(L, -2, ("ItemId"));
        }

        lua_getglobal(L, ("buffer"));
        if (lua_istable(L, -1)) {
            lua_getfield(L, -1, ("fromstring"));
            if (lua_isfunction(L, -1)) {
                lua_pushlstring(L, reinterpret_cast<const char*>(bytes), size);
                if (lua_pcall(L, 1, 1, 0) == LUA_OK) {
                    lua_remove(L, -2); // drop the buffer table
                    lua_setfield(L, -2, ("AsBuffer"));
                } else {
                    lua_pop(L, 2);
                }
            } else {
                lua_pop(L, 2);
            }
        } else {
            lua_pop(L, 1);
        }
        lua_newtable(L);
        for (uint32_t i = 0; i < size; i++) {
            lua_pushinteger(L, (int)bytes[i]);
            lua_rawseti(L, -2, (int)(i + 1));
        }
        lua_setfield(L, -2, ("AsArray"));

        lua_pushlstring(L, reinterpret_cast<const char*>(bytes), size);
        lua_setfield(L, -2, ("AsString"));

        if (isSend) {
            lua_pushcfunction(L, readonly_setdata, ("Raknet.Packet.SetData"));
            lua_setfield(L, -2, ("SetData"));
            lua_pushcfunction(L, readonly_block, ("Raknet.Packet.Block"));
            lua_setfield(L, -2, ("Block"));
        } else {
            lua_pushcfunction(L, [](lua_State*) -> int { return 0; }, ("Raknet.Packet.SetData"));
            lua_setfield(L, -2, ("SetData"));
            lua_pushcfunction(L, [](lua_State*) -> int { return 0; }, ("Raknet.Packet.Block"));
            lua_setfield(L, -2, ("Block"));
        }
    }

    static thread_local bool g_inSyncSendHook = false;

    static int editable_setdata(lua_State* L)
    {
        SyncSendReq* req = (SyncSendReq*)lua_touserdata(L, lua_upvalueindex(1));
        if (!req) return 0;
        int idx = 1;
        if (lua_istable(L, 1) && !lua_isnone(L, 2)) idx = 2;

        const uint8_t* src = nullptr;
        size_t n = 0;
        if (lua_isbuffer(L, idx)) {
            src = (const uint8_t*)lua_tobuffer(L, idx, &n);
        } else if (lua_type(L, idx) == LUA_TSTRING) {
            src = (const uint8_t*)lua_tolstring(L, idx, &n);
        } else if (lua_istable(L, idx)) {
            int len = (int)lua_objlen(L, idx);
            req->replacement.resize(len);
            for (int i = 0; i < len; i++) {
                lua_rawgeti(L, idx, i + 1);
                req->replacement[i] = (uint8_t)lua_tointeger(L, -1);
                lua_pop(L, 1);
            }
            req->modified = true;
            return 0;
        } else {
            luaL_typeerror(L, idx, "buffer, table or string");
            return 0;
        }
        req->replacement.assign(src, src + n);
        req->modified = true;
        return 0;
    }

    static int editable_block(lua_State* L)
    {
        SyncSendReq* req = (SyncSendReq*)lua_touserdata(L, lua_upvalueindex(1));
        if (req) {
            req->blocked = true;
        }
        return 0;
    }

    void pushEditableSendPacket(lua_State* L, SyncSendReq* req)
    {
        lua_newtable(L);

        const uint8_t* bytes = req->orig.data();
        uint32_t size = (uint32_t)req->orig.size();

        lua_pushinteger(L, (int)size);
        lua_setfield(L, -2, ("Size"));
        lua_pushinteger(L, (int)req->priority);
        lua_setfield(L, -2, ("Priority"));
        lua_pushinteger(L, (int)req->reliability);
        lua_setfield(L, -2, ("Reliability"));
        lua_pushinteger(L, (int)(unsigned char)req->orderingChannel);
        lua_setfield(L, -2, ("OrderingChannel"));

        if (size >= 1) {
            lua_pushinteger(L, (int)bytes[0]);
            lua_setfield(L, -2, ("Id"));
            lua_pushinteger(L, (int)bytes[0]);
            lua_setfield(L, -2, ("PacketId"));
        }
        if (size >= 2) {
            lua_pushinteger(L, (int)bytes[1]);
            lua_setfield(L, -2, ("ItemId"));
        }

        void* buf = lua_newbuffer(L, size);
        if (buf && size) memcpy(buf, bytes, size);
        lua_setfield(L, -2, ("AsBuffer"));

        lua_newtable(L);
        for (uint32_t i = 0; i < size; i++) {
            lua_pushinteger(L, (int)bytes[i]);
            lua_rawseti(L, -2, (int)(i + 1));
        }
        lua_setfield(L, -2, ("AsArray"));

        lua_pushlstring(L, reinterpret_cast<const char*>(bytes), size);
        lua_setfield(L, -2, ("AsString"));

        lua_pushlightuserdata(L, req);
        lua_pushcclosure(L, editable_setdata, ("Raknet.SendPacket.SetData"), 1);
        lua_setfield(L, -2, ("SetData"));

        lua_pushlightuserdata(L, req);
        lua_pushcclosure(L, editable_block, ("Raknet.SendPacket.Block"), 1);
        lua_setfield(L, -2, ("Block"));
    }

    static std::vector<int> CollectRefs(const std::vector<LuaCallbacks>& cbs)
    {
        std::vector<int> refs;
        refs.reserve(cbs.size());
        for (auto& cb : cbs)
            refs.push_back(cb.ref);
        return refs;
    }

    static std::atomic<DWORD> g_luaThreadId{ 0 };
    static std::atomic<ULONGLONG> g_lastDrainTick{ 0 };
    static std::atomic<lua_State*> g_hookState{ nullptr };

    static void RunSyncReqOn(lua_State* L, SyncSendReq* req)
    {
        int origTop = lua_gettop(L);
        if (lua_checkstack(L, 4)) {
            lua_State* cbThread = lua_newthread(L);
            if (cbThread && lua_checkstack(cbThread, 8)) {
                lua_getref(cbThread, req->ref);
                if (lua_type(cbThread, -1) == LUA_TFUNCTION) {
                    pushEditableSendPacket(cbThread, req);
                    const bool prev = g_inSyncSendHook;
                    g_inSyncSendHook = true;
                    int rc = lua_pcall(cbThread, 1, 0, 0);
                    g_inSyncSendHook = prev;
                    if (rc != LUA_OK) {
                        const char* err = lua_tostring(cbThread, -1);
                        if (err) {
                            OutputDebugStringA(("[Raknet] send hook error: "));
                            OutputDebugStringA(err);
                            OutputDebugStringA(("\n"));
                        }
                        lua_pop(cbThread, 1);
                    }
                } else {
                    lua_pop(cbThread, 1);
                }
            }
        }
        lua_settop(L, origTop);
    }

    void ProcessCallbacks(lua_State* L)
    {
        if (!L) return;
        if (!enabled.load(std::memory_order_relaxed))
        {
            {
                std::lock_guard<std::mutex> lock(callbackQueueMutex);
                callbackQueue.clear();
            }
            std::vector<SyncSendReq*> reqs;
            {
                std::lock_guard<std::mutex> lock(syncSendQueueMutex);
                reqs.swap(syncSendQueue);
            }
            for (auto* r : reqs) {
                std::lock_guard<std::mutex> lk(r->mu);
                r->done = true;
                r->cv.notify_all();
            }
            return;
        }

        g_luaThreadId.store(GetCurrentThreadId(), std::memory_order_relaxed);
        g_hookState.store(L, std::memory_order_relaxed);
        g_lastDrainTick.store(GetTickCount64(), std::memory_order_relaxed);

        {
            std::vector<SyncSendReq*> reqs;
            {
                std::lock_guard<std::mutex> lock(syncSendQueueMutex);
                reqs.swap(syncSendQueue);
            }
            for (SyncSendReq* req : reqs) {
                RunSyncReqOn(L, req);
                std::lock_guard<std::mutex> lk(req->mu);
                req->done = true;
                req->cv.notify_all();
            }
        }

        std::vector<QueuedCallback> batch;
        {
            std::lock_guard<std::mutex> lock(callbackQueueMutex);
            if (callbackQueue.empty()) return;
            batch.swap(callbackQueue);
        }

        char dbg[128];
        sprintf_s(dbg, ("[Raknet] ProcessCallbacks: draining %zu items\n"), batch.size());
        OutputDebugStringA(dbg);

        int origTop = lua_gettop(L);
        for (auto& qc : batch) {
            if (!lua_checkstack(L, 4)) break;
            lua_State* cbThread = lua_newthread(L);
            if (!cbThread || !lua_checkstack(cbThread, 8)) {
                lua_settop(L, origTop);
                continue;
            }
            lua_getref(cbThread, qc.ref);
            if (lua_type(cbThread, -1) != LUA_TFUNCTION) {
                lua_pop(cbThread, 1);
                lua_settop(L, origTop);
                continue;
            }

            if (qc.isSend) {
                g_statHooksRun.fetch_add(1, std::memory_order_relaxed);
                g_capture.armed = true;
                g_capture.blocked = false;
                g_capture.replaced = false;
                g_capture.origSize = qc.size;
                g_capture.origPid = qc.size >= 1 ? qc.data[0] : 0xFFFFFFFF;
                g_capture.origBytes.assign(qc.data.begin(), qc.data.end());
                g_capture.newBytes.clear();
            }
            pushPacketUserdata(cbThread, qc.data.data(), qc.size, qc.priority, qc.reliability, qc.orderingChannel, qc.isSend);

            int pcallRc = lua_pcall(cbThread, 1, 0, 0);

            if (qc.isSend) {
                g_capture.armed = false;
                const int pid = (int)g_capture.origPid;
                if (pid >= 0 && pid <= 255 && (g_capture.blocked || g_capture.replaced)) {
                    std::lock_guard<std::mutex> rl(g_ruleMutex);
                    ReplayRule& r = g_rules[pid];
                    r.active = true;
                    r.ownerRef = qc.ref;
                    r.updatedTick = GetTickCount64();
                    r.block = g_capture.blocked;
                    r.fullReplace = false;
                    r.full.clear();
                    r.patch.clear();
                    if (!g_capture.blocked && g_capture.replaced) {
                        if (g_capture.newBytes.size() != g_capture.origSize) {
                            r.fullReplace = true;
                            r.full = g_capture.newBytes;
                        } else {
                            for (uint32_t i = 0; i < g_capture.origSize; i++) {
                                if (g_capture.origBytes[i] != g_capture.newBytes[i])
                                    r.patch.emplace_back(i, g_capture.newBytes[i]);
                            }
                            if (r.patch.empty()) r.active = false;
                        }
                    }
                    if (r.active) {
                        g_statRulesBuilt.fetch_add(1, std::memory_order_relaxed);
                        g_statLastRulePid.store(pid, std::memory_order_relaxed);
                    }
                } else if (pid >= 0 && pid <= 255) {
                    std::lock_guard<std::mutex> rl(g_ruleMutex);
                    ReplayRule& r = g_rules[pid];
                    if (r.active && r.ownerRef == qc.ref)
                        r = ReplayRule{};
                }
            }

            if (pcallRc != LUA_OK) {
                const char* err = lua_tostring(cbThread, -1);
                if (err) {
                    OutputDebugStringA(("[Raknet] hook error: "));
                    OutputDebugStringA(err);
                    OutputDebugStringA(("\n"));
                }
                lua_pop(cbThread, 1);
            }
            lua_settop(L, origTop);
        }
    }

    static std::atomic<bool> hasSendHooks{ false };
    static std::atomic<bool> hasReceiveHooks{ false };

    static bool CheckMemory(uintptr_t address)
    {
        if (address < 0x10000 || address > 0x7FFFFFFFFFFF)
            return false;
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(reinterpret_cast<LPCVOID>(address), &mbi, sizeof(mbi)) == 0)
            return false;
        if (mbi.State != MEM_COMMIT)
            return false;
        if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))
            return false;
        return true;
    }

    static bool TryExtractBitStream(int64_t* bitStream, uint8_t*& outBytes, uint32_t& outSize, uint32_t& outBits)
    {
        outBytes = nullptr;
        outSize = 0;
        outBits = 0;
        if (!bitStream || !CheckMemory(reinterpret_cast<uintptr_t>(bitStream)))
            return false;
        __try
        {
            uintptr_t realBitStream = bitStream[0];
            if (!realBitStream || !CheckMemory(realBitStream + 0x34))
                return false;
            outBytes = *reinterpret_cast<uint8_t**>(realBitStream + 0x10);
            outSize = *reinterpret_cast<uint32_t*>(realBitStream + 0x30);
            outBits = *reinterpret_cast<uint32_t*>(realBitStream + 0x18);
            if (!outBytes || outSize == 0 || outSize > 0x100000 || !CheckMemory(reinterpret_cast<uintptr_t>(outBytes)))
                return false;
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            outBytes = nullptr;
            outSize = 0;
            outBits = 0;
            return false;
        }
    }

    static bool TryExtractReceivedPacket(void* packet, uint8_t*& outBytes, uint32_t& outSize)
    {
        outBytes = nullptr;
        outSize = 0;
        if (!packet || !CheckMemory(reinterpret_cast<uintptr_t>(packet) + 0x30))
            return false;
        __try
        {
            uintptr_t base = reinterpret_cast<uintptr_t>(packet);
            uint8_t* p0 = *reinterpret_cast<uint8_t**>(base + 0x00);
            uint32_t s0 = *reinterpret_cast<uint32_t*>(base + 0x08);
            if (p0 && s0 > 0 && s0 <= 0x100000 && CheckMemory(reinterpret_cast<uintptr_t>(p0)))
            {
                outBytes = p0;
                outSize = s0;
                return true;
            }
            uint32_t s1 = *reinterpret_cast<uint32_t*>(base + 0x20);
            uint8_t* p1 = *reinterpret_cast<uint8_t**>(base + 0x28);
            if (p1 && s1 > 0 && s1 <= 0x100000 && CheckMemory(reinterpret_cast<uintptr_t>(p1)))
            {
                outBytes = p1;
                outSize = s1;
                return true;
            }
            return false;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            outBytes = nullptr;
            outSize = 0;
            return false;
        }
    }

    static void ApplyBitStreamReplacement(int64_t* bitStream, uint8_t* packetBytes,
                                          uint32_t packetSize, const uint8_t* newData,
                                          uint32_t newSize)
    {
        __try {
            uintptr_t realBitStream = bitStream[0];
            if (newSize <= packetSize) {
                memcpy(packetBytes, newData, newSize);
                if (newSize != packetSize) {
                    *reinterpret_cast<uint32_t*>(realBitStream + 0x30) = newSize;
                    *reinterpret_cast<uint32_t*>(realBitStream + 0x18) = newSize * 8;
                }
            } else {
                memcpy(packetBytes, newData, packetSize);
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }

    static void ApplyRawReplacement(uint8_t* rawPtr, uint32_t origLen,
                                    const uint8_t* newData, uint32_t newSize)
    {
        __try {
            uint32_t copy = (newSize <= origLen) ? newSize : origLen;
            memcpy(rawPtr, newData, copy);
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }

    static bool RunSyncSendHooks(const uint8_t* bytes, uint32_t size,
                                 PacketPriority priority, PacketReliability reliability,
                                 char orderingChannel, std::vector<uint8_t>& outBytes,
                                 bool& outReplaced)
    {
        outReplaced = false;
        if (g_inSyncSendHook) return false;

        std::vector<int> refs;
        {
            std::lock_guard<std::mutex> hlock(hooksMutex);
            if (OnSharedSendCallbacks.empty()) return false;
            refs = CollectRefs(OnSharedSendCallbacks);
        }

        const int pid = size >= 1 ? (int)bytes[0] : -1;

        {
            {
                std::lock_guard<std::mutex> lock(callbackQueueMutex);
                if (callbackQueue.size() < 512) {
                    for (int ref : refs) {
                        QueuedCallback qc;
                        qc.ref = ref;
                        qc.data.assign(bytes, bytes + size);
                        qc.size = size;
                        qc.priority = priority;
                        qc.reliability = reliability;
                        qc.orderingChannel = orderingChannel;
                        qc.isSend = true;
                        callbackQueue.push_back(std::move(qc));
                    }
                }
            }
            if (pid >= 0) {
                bool blk = ApplyReplayRule(pid, const_cast<uint8_t*>(bytes), size, outBytes, outReplaced);
                if (blk) return true;
            }
            return false;
        }
    }

    int64_t __fastcall rakpeerSendSharedHook(int64_t* _this, int64_t* bitStream, PacketPriority priority, PacketReliability reliability, char orderingChannel, int64_t* systemIdentifier, bool Broadcast, uint32_t ForceReceiptNumber, uint64_t unk)
    {
        if (!original_raknet_send) {
            return 0;
        }
        if (!enabled.load(std::memory_order_relaxed))
            return original_raknet_send(_this, bitStream, priority, reliability, orderingChannel,
                systemIdentifier, Broadcast, ForceReceiptNumber, unk);

        uint8_t* packetBytes = nullptr;
        uint32_t packetSize = 0;
        uint32_t bitsUsed = 0;
        if (!TryExtractBitStream(bitStream, packetBytes, packetSize, bitsUsed))
            return original_raknet_send(_this, bitStream, priority, reliability, orderingChannel, systemIdentifier, Broadcast, ForceReceiptNumber, unk);

        g_statSendsSeen.fetch_add(1, std::memory_order_relaxed);
        if (packetSize >= 1) g_statPerIdSeen[packetBytes[0]].fetch_add(1, std::memory_order_relaxed);
        g_statRakPeerSends.fetch_add(1, std::memory_order_relaxed);
        uint8_t packetId = packetBytes[0];
        ItemType itemId = (packetSize > 1) ? (ItemType)packetBytes[1] : ItemTypeEnd;

        if (!capturePaused)
            RecordPacket(packetId, (uint8_t)itemId, bitsUsed, priority, reliability, orderingChannel, packetSize, packetBytes, Broadcast, ForceReceiptNumber);

        if (desyncPing && (packetId == 0x00 || packetId == 0x01 || packetId == 0x03)) {
            MarkLastPacketBlocked();
            return 0;
        }

        if (desyncing && packetId == 0xA1) {
            packetBytes[0] = 0xFF;
            packetBytes[1] = 0xFF;
            packetBytes[2] = 0xFF;
            packetBytes[3] = 0xFF;
            packetBytes[4] = 0xFF;
            packetBytes[5] = 0xFF;
        }

        if (hasSendHooks.load(std::memory_order_relaxed)) {
            std::vector<uint8_t> newBytes;
            bool replaced = false;
            bool blocked = RunSyncSendHooks(packetBytes, packetSize, priority,
                                            reliability, orderingChannel,
                                            newBytes, replaced);
            if (blocked) {
                MarkLastPacketBlocked();
                return 0;
            }
            if (replaced && !newBytes.empty())
                ApplyBitStreamReplacement(bitStream, packetBytes, packetSize,
                                          newBytes.data(), (uint32_t)newBytes.size());
        }

        return original_raknet_send(
            _this, bitStream, priority, reliability, orderingChannel,
            systemIdentifier, Broadcast, ForceReceiptNumber, unk
        );
    }

    void* __fastcall rakpeerReceiveHook(int64_t* _this)
    {
        if (!original_raknet_receive)
            return nullptr;

        void* packet = original_raknet_receive(_this);

        if (!packet)
            return nullptr;
        if (!enabled.load(std::memory_order_relaxed))
            return packet;

        uint8_t* packetBytes = nullptr;
        uint32_t packetSize = 0;
        if (!TryExtractReceivedPacket(packet, packetBytes, packetSize))
            return packet;

        uint8_t packetId = packetBytes[0];
        ItemType itemId = (packetSize > 1) ? (ItemType)packetBytes[1] : ItemTypeEnd;

        if (!capturePaused)
            RecordPacket(packetId, (uint8_t)itemId, 0, MEDIUM_PRIORITY, RELIABLE_ORDERED, 0, packetSize, packetBytes, false, 0);

        if (hasReceiveHooks.load(std::memory_order_relaxed)) {
            std::lock_guard<std::mutex> hlock(hooksMutex);
            if (!OnSharedReceiveCallbacks.empty()) {
                std::lock_guard<std::mutex> lock(callbackQueueMutex);
                for (auto& cb : OnSharedReceiveCallbacks) {
                    if (cb.packetId >= 0 && cb.packetId != (int)packetId)
                        continue;

                    QueuedCallback qc;
                    qc.ref = cb.ref;
                    qc.data.assign(packetBytes, packetBytes + packetSize);
                    qc.size = packetSize;
                    qc.priority = MEDIUM_PRIORITY;
                    qc.reliability = RELIABLE_ORDERED;
                    qc.orderingChannel = 0;
                    qc.isSend = false;
                    callbackQueue.push_back(std::move(qc));
                }
            }
        }

        return packet;
    }

    void InitializeHook(uintptr_t Peer)
    {
        if (hooked || !Peer || !CheckMemory(Peer + 0x300))
            return;

        const uintptr_t expectedVtable = Offsets::Raknet::PeerVTable;
        uintptr_t RakPeer = *reinterpret_cast<uintptr_t*>(Peer + Offsets::Raknet::RakPeer);
        uintptr_t matchedOff = Offsets::Raknet::RakPeer;

        auto hasExpectedVtable = [&](uintptr_t candidate) -> bool {
            if (!candidate || !CheckMemory(candidate)) return false;
            uintptr_t vt = *reinterpret_cast<uintptr_t*>(candidate);
            return vt == expectedVtable;
        };

        if (!hasExpectedVtable(RakPeer)) {
            for (uintptr_t off = 0x100; off <= 0x300; off += 8) {
                uintptr_t cand = *reinterpret_cast<uintptr_t*>(Peer + off);
                if (hasExpectedVtable(cand)) {
                    RakPeer = cand;
                    matchedOff = off;
                    break;
                }
            }
        }

        if (!RakPeer || !CheckMemory(RakPeer))
            return;

        void** original_vftable = *reinterpret_cast<void***>(RakPeer);
        if (!original_vftable || !CheckMemory(reinterpret_cast<uintptr_t>(original_vftable)))
            return;

        if (reinterpret_cast<uintptr_t>(original_vftable) != expectedVtable)
            return;

        const size_t slotCount = Offsets::Raknet::VTableSlotCount;
        if (!CheckMemory(reinterpret_cast<uintptr_t>(original_vftable + slotCount - 1)))
            return;

        void** raw_vftable = new void*[slotCount + 1]{};
        if (CheckMemory(reinterpret_cast<uintptr_t>(original_vftable - 1)))
            raw_vftable[0] = original_vftable[-1];
        void** new_vftable = raw_vftable + 1;
        memcpy(new_vftable, original_vftable, sizeof(void*) * slotCount);

        original_vftable_saved = original_vftable;
        current_vftable = new_vftable;
        RakPeer_instance = RakPeer;

        original_raknet_send = reinterpret_cast<send_fn_t>(original_vftable[Offsets::Raknet::idx_Send]);
        original_raknet_receive = reinterpret_cast<receive_fn_t>(original_vftable[Offsets::Raknet::idx_Receive]);

        new_vftable[Offsets::Raknet::idx_Send] = reinterpret_cast<void*>(&rakpeerSendSharedHook);
        new_vftable[Offsets::Raknet::idx_Receive] = reinterpret_cast<void*>(&rakpeerReceiveHook);

        *reinterpret_cast<void***>(RakPeer) = new_vftable;

        hooked = true;
        OutputDebugStringA("[Raknet] hook installed");
    }

    static bool SafeCopyRbxPayload(uint64_t a2, uint64_t a3, uint8_t* outBuf, uint32_t maxCopy, uint32_t& outCopyLen, uint32_t& outFullSize, uint8_t*& outRawPtr)
    {
        outCopyLen = 0;
        outFullSize = 0;
        outRawPtr = nullptr;
        __try
        {
            uint8_t* d = nullptr;
            uint32_t s = 0;
            if (a3 > 0x10000 && CheckMemory((uintptr_t)a3 + 0x10)) {
                uintptr_t payload = *reinterpret_cast<uintptr_t*>(a3);
                if (payload > 0x10000 && CheckMemory(payload + 0x38)) {
                    uint8_t* pd = *reinterpret_cast<uint8_t**>(payload + Offsets::RbxTransport::RawPayloadDataOff);
                    uint32_t ps = *reinterpret_cast<uint32_t*>(payload + Offsets::RbxTransport::PayloadLenOff);
                    if (pd && ps > 0 && ps <= 0x100000 && CheckMemory((uintptr_t)pd) && CheckMemory((uintptr_t)pd + (size_t)ps - 1)) {
                        d = pd;
                        s = ps;
                    }
                }
            }
            if (!d && a2 > 0x10000 && a3 > 0 && a3 <= 0x100000 && CheckMemory((uintptr_t)a2) && CheckMemory((uintptr_t)a2 + (size_t)a3 - 1)) {
                d = reinterpret_cast<uint8_t*>(a2);
                s = static_cast<uint32_t>(a3);
            }
            if (!d || s == 0) return false;
            outFullSize = s;
            outRawPtr = d;
            outCopyLen = (s < maxCopy) ? s : maxCopy;
            memcpy(outBuf, d, outCopyLen);
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            outCopyLen = 0;
            outFullSize = 0;
            outRawPtr = nullptr;
            return false;
        }
    }

    static void SafeCorruptPacket(uint8_t* rawPtr)
    {
        __try {
            for (int i = 0; i < 6; i++) rawPtr[i] = 0xFF;
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }

    static bool HandleRbxOutgoingPacket(const char* tag, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, uint64_t a6)
    {
        if (!enabled.load(std::memory_order_relaxed))
            return false;

        uint8_t localBuf[2048];
        uint32_t copyLen = 0;
        uint32_t packetSize = 0;
        uint8_t* rawPtr = nullptr;
        if (!SafeCopyRbxPayload(a2, a3, localBuf, sizeof(localBuf), copyLen, packetSize, rawPtr) || copyLen == 0)
            return false;

        g_statSendsSeen.fetch_add(1, std::memory_order_relaxed);
        g_statRbxConnSends.fetch_add(1, std::memory_order_relaxed);
        if (copyLen >= 1) g_statPerIdSeen[localBuf[0]].fetch_add(1, std::memory_order_relaxed);
        uint8_t packetId = localBuf[0];
        ItemType itemId = (copyLen > 1) ? (ItemType)localBuf[1] : ItemTypeEnd;

        if (!capturePaused)
            RecordPacket(packetId, (uint8_t)itemId, packetSize * 8, HIGH_PRIORITY, RELIABLE_ORDERED, 0, copyLen, localBuf, false, 0);

        if (desyncPing && (packetId == 0x00 || packetId == 0x01 || packetId == 0x03)) {
            MarkLastPacketBlocked();
            return true; // drop
        }

        if (desyncing && packetId == 0xA1 && copyLen >= 6 && rawPtr) {
            SafeCorruptPacket(rawPtr);
        }

        if (hasSendHooks.load(std::memory_order_relaxed)) {
            std::vector<uint8_t> newBytes;
            bool replaced = false;
            uint8_t* writeBuf = rawPtr ? rawPtr : localBuf;
            bool blocked = RunSyncSendHooks(writeBuf, copyLen, HIGH_PRIORITY,
                                            RELIABLE_ORDERED, 0, newBytes, replaced);
            if (blocked) { MarkLastPacketBlocked(); return true; }
            if (replaced && !newBytes.empty() && rawPtr)
                ApplyRawReplacement(rawPtr, copyLen, newBytes.data(), (uint32_t)newBytes.size());
        }
        return false;
    }

    uint64_t __fastcall rbxConnSendRawHook(void* _this, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, uint64_t a6)
    {
        if (HandleRbxOutgoingPacket("RBX_SENDRAW", a2, a3, a4, a5, a6))
            return 0;
        return original_rbx_sendraw ? original_rbx_sendraw(_this, a2, a3, a4, a5, a6) : 0;
    }

    uint64_t __fastcall rbxConnSendHook(void* _this, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, uint64_t a6)
    {
        if (HandleRbxOutgoingPacket("RBX_SEND", a2, a3, a4, a5, a6))
            return 0;
        return original_rbx_send ? original_rbx_send(_this, a2, a3, a4, a5, a6) : 0;
    }

    using rbx_recv_fn_t = uintptr_t(__fastcall*)(uintptr_t, uintptr_t);
    static rbx_recv_fn_t original_rbx_recv = nullptr;

    static void HandleRbxIncomingPacket(const uint8_t* data, uint32_t size)
    {
        if (!data || size == 0 || size > 65536 || !enabled.load(std::memory_order_relaxed))
            return;

        uint8_t packetId = data[0];
        ItemType itemId = (size > 1) ? static_cast<ItemType>(data[1]) : ItemTypeEnd;

        if (!capturePaused)
            RecordPacket(packetId, static_cast<uint8_t>(itemId), 0, MEDIUM_PRIORITY, RELIABLE_ORDERED, 0, size, const_cast<uint8_t*>(data), false, 0);

        if (hasReceiveHooks.load(std::memory_order_relaxed)) {
            std::lock_guard<std::mutex> hlock(hooksMutex);
            if (!OnSharedReceiveCallbacks.empty()) {
                std::lock_guard<std::mutex> lock(callbackQueueMutex);
                for (auto& cb : OnSharedReceiveCallbacks) {
                    if (cb.packetId >= 0 && cb.packetId != static_cast<int>(packetId))
                        continue;

                    QueuedCallback qc;
                    qc.ref = cb.ref;
                    qc.data.assign(data, data + size);
                    qc.size = size;
                    qc.priority = MEDIUM_PRIORITY;
                    qc.reliability = RELIABLE_ORDERED;
                    qc.orderingChannel = 0;
                    qc.isSend = false;
                    callbackQueue.push_back(std::move(qc));
                }
            }
        }
    }

    static uintptr_t __fastcall rbxConnRecvHook(uintptr_t _this, uintptr_t outVec)
    {
        uintptr_t ret = original_rbx_recv ? original_rbx_recv(_this, outVec) : 0;
        if (!outVec || !CheckMemory(outVec + 0x10))
            return ret;

        uintptr_t begin = *reinterpret_cast<uintptr_t*>(outVec + 0x00);
        uintptr_t end = *reinterpret_cast<uintptr_t*>(outVec + 0x08);
        if (end <= begin || !CheckMemory(begin) || !CheckMemory(end - 1))
            return ret;

        constexpr uintptr_t kElemStride = 0x58;
        for (uintptr_t elem = begin; elem + kElemStride <= end; elem += kElemStride) {
            uint8_t isInline = *reinterpret_cast<uint8_t*>(elem + 0x38);
            uintptr_t offset = *reinterpret_cast<uintptr_t*>(elem + 0x40);
            const uint8_t* data = nullptr;
            size_t size = 0;

            if (isInline == 0) {
                uintptr_t ptr = *reinterpret_cast<uintptr_t*>(elem + 0x00);
                uintptr_t endPtr = *reinterpret_cast<uintptr_t*>(elem + 0x08);
                if (ptr && endPtr > ptr + offset) {
                    size_t len = static_cast<size_t>(endPtr - (ptr + offset));
                    if (len > 0 && len <= 65536 && CheckMemory(ptr + offset) && CheckMemory(endPtr - 1)) {
                        data = reinterpret_cast<const uint8_t*>(ptr + offset);
                        size = len;
                    }
                }
            } else {
                uintptr_t inlineEnd = *reinterpret_cast<uintptr_t*>(elem + 0x20);
                if (inlineEnd > offset && inlineEnd <= 0x20) {
                    data = reinterpret_cast<const uint8_t*>(elem + 0x18 + offset);
                    size = static_cast<size_t>(inlineEnd - offset);
                }
            }

            if (data && size > 0)
                HandleRbxIncomingPacket(data, static_cast<uint32_t>(size));
        }
        return ret;
    }

    inline std::mutex rbxConnTrackMutex;
    inline std::vector<uintptr_t> rbxConnHooks;      // live hooked conns
    inline std::vector<void**>    rbxConnNewVts;     // the new vtables we allocated

    void HookRbxTransportConn(uintptr_t conn)
    {
        if (!conn || !CheckMemory(conn))
            return;
        void** origVT = *reinterpret_cast<void***>(conn);
        if (!origVT || !CheckMemory(reinterpret_cast<uintptr_t>(origVT)))
            return;

        const size_t slotCount = Offsets::RbxTransport::VTableSlotCount;
        if (!CheckMemory(reinterpret_cast<uintptr_t>(origVT + slotCount - 1)))
            return;

        if (origVT[Offsets::RbxTransport::SendSlot] == reinterpret_cast<void*>(&rbxConnSendHook))
            return;

        {
            std::lock_guard<std::mutex> lk(rbxConnTrackMutex);
            if (std::find(rbxConnHooks.begin(), rbxConnHooks.end(), conn) != rbxConnHooks.end())
                return;
        }

        void** rawVT = new void*[slotCount + 1]{};
        if (CheckMemory(reinterpret_cast<uintptr_t>(origVT - 1)))
            rawVT[0] = origVT[-1];
        void** newVT = rawVT + 1;
        memcpy(newVT, origVT, sizeof(void*) * slotCount);

        if (!original_rbx_send) {
            rbxconn_orig_vftable = origVT;
            rbxconn_new_vftable = newVT;
            RbxConn_instance = conn;
            original_rbx_sendraw = reinterpret_cast<rbx_send_fn_t>(origVT[Offsets::RbxTransport::SendRawSlot]);
            original_rbx_send = reinterpret_cast<rbx_send_fn_t>(origVT[Offsets::RbxTransport::SendSlot]);
            original_rbx_recv = reinterpret_cast<rbx_recv_fn_t>(origVT[21]);
        }

        newVT[Offsets::RbxTransport::SendRawSlot] = reinterpret_cast<void*>(&rbxConnSendRawHook);
        newVT[Offsets::RbxTransport::SendSlot] = reinterpret_cast<void*>(&rbxConnSendHook);
        newVT[21] = reinterpret_cast<void*>(&rbxConnRecvHook);

        *reinterpret_cast<void***>(conn) = newVT;

        {
            std::lock_guard<std::mutex> lk(rbxConnTrackMutex);
            rbxConnHooks.push_back(conn);
            rbxConnNewVts.push_back(newVT);
        }
        rbxConnHooked = true;
        g_statConnsHooked.fetch_add(1, std::memory_order_relaxed);
    }

    void DiagScan(lua_State* L, uintptr_t recvJob)
    {
        static ULONGLONG lastScan = 0;
        const ULONGLONG now = GetTickCount64();
        if (!L || now - lastScan < 250) return;
        lastScan = now;

        const uintptr_t connVT = Offsets::RbxTransport::ConnVTable;

        auto scanObj = [&](uintptr_t obj, uintptr_t maxOff) {
            if (!obj || !CheckMemory(obj + maxOff)) return;
            for (uintptr_t o1 = 0; o1 <= maxOff; o1 += 8) {
                uintptr_t p1 = *reinterpret_cast<uintptr_t*>(obj + o1);
                if (!p1 || !CheckMemory(p1)) continue;
                uintptr_t vt1 = *reinterpret_cast<uintptr_t*>(p1);
                if (vt1 == connVT) {
                    HookRbxTransportConn(p1);
                }
            }
        };

        if (recvJob)
            scanObj(recvJob, 0x400);

        int top = lua_gettop(L);
        lua_getglobal(L, "game");
        if (lua_type(L, -1) == LUA_TUSERDATA) {
            lua_getfield(L, -1, "FindFirstChildOfClass");
            lua_pushvalue(L, -2);
            lua_pushstring(L, "NetworkClient");
            if (lua_pcall(L, 2, 1, 0) == LUA_OK && lua_isuserdata(L, -1)) {
                uintptr_t nc = *reinterpret_cast<uintptr_t*>(lua_touserdata(L, -1));
                lua_getfield(L, -1, "FindFirstChildOfClass");
                lua_pushvalue(L, -2);
                lua_pushstring(L, "ClientReplicator");
                uintptr_t rep = 0;
                if (lua_pcall(L, 2, 1, 0) == LUA_OK && lua_isuserdata(L, -1)) {
                    rep = *reinterpret_cast<uintptr_t*>(lua_touserdata(L, -1));
                }
                if (rep) {
                    if (nc) scanObj(nc, 0x800);
                    scanObj(rep, 0x1000);
                }
            }
        }
        lua_settop(L, top);
    }
    bool ShouldHook()
    {
        return hookRequested.load(std::memory_order_relaxed) ||
            hasSendHooks.load(std::memory_order_relaxed) ||
            hasReceiveHooks.load(std::memory_order_relaxed) ||
            desyncing ||
            desyncPing;
    }

    int raknet_desync(lua_State* L)
    {
        desyncing = lua_toboolean(L, 1);
        if (desyncing)
            hookRequested.store(true, std::memory_order_relaxed);
        return 0;
    }

    int raknet_add_send_hook(lua_State* L)
    {
        luaL_checktype(L, 1, LUA_TFUNCTION);

        lua_pushvalue(L, 1);
        int ref = lua_ref(L, -1);

        {
            std::lock_guard<std::mutex> lock(hooksMutex);
            OnSharedSendCallbacks.push_back({ Shared::VoltState, ref, -1 });
            hasSendHooks.store(true, std::memory_order_relaxed);
            hookRequested.store(true, std::memory_order_relaxed);
        }

        char buf[128];
        sprintf_s(buf, ("[Raknet] add_send_hook ref=%d total=%zu"), ref, OnSharedSendCallbacks.size());
        OutputDebugStringA(buf);

        lua_pushvalue(L, 1);
        return 1;
    }

    int raknet_remove_send_hook(lua_State* L)
    {
        if (lua_type(L, 1) != LUA_TFUNCTION) {
            lua_pushboolean(L, false);
            return 1;
        }

        const void* targetFn = lua_topointer(L, 1);

        std::lock_guard<std::mutex> lock(hooksMutex);
        for (size_t i = 0; i < OnSharedSendCallbacks.size(); i++) {
            lua_getref(L, OnSharedSendCallbacks[i].ref);
            const void* refFn = lua_topointer(L, -1);
            lua_pop(L, 1);

            if (refFn && refFn == targetFn) {
                lua_unref(L, OnSharedSendCallbacks[i].ref);
                OnSharedSendCallbacks.erase(OnSharedSendCallbacks.begin() + i);
                hasSendHooks.store(!OnSharedSendCallbacks.empty(), std::memory_order_relaxed);
                if (OnSharedSendCallbacks.empty()) {
                    std::lock_guard<std::mutex> rl(g_ruleMutex);
                    for (int k = 0; k < 256; k++) g_rules[k] = ReplayRule{};
                }
                lua_pushboolean(L, true);
                return 1;
            }
        }

        lua_pushboolean(L, false);
        return 1;
    }

    int raknet_add_receive_hook(lua_State* L)
    {
        luaL_checktype(L, 1, LUA_TFUNCTION);

        int packetId = (int)luaL_optinteger(L, 2, -1);

        lua_pushvalue(L, 1);
        int ref = lua_ref(L, -1);

        {
            std::lock_guard<std::mutex> lock(hooksMutex);
            OnSharedReceiveCallbacks.push_back({ Shared::VoltState, ref, packetId });
            hasReceiveHooks.store(true, std::memory_order_relaxed);
            hookRequested.store(true, std::memory_order_relaxed);
        }

        char buf[160];
        sprintf_s(buf, "[Raknet] add_receive_hook ref=%d packetId=%s total=%zu",
            ref,
            packetId < 0 ? "ALL" : std::to_string(packetId).c_str(),
            OnSharedReceiveCallbacks.size());
        OutputDebugStringA(buf);

        lua_pushvalue(L, 1);
        return 1;
    }

    int raknet_remove_receive_hook(lua_State* L)
    {
        if (lua_type(L, 1) != LUA_TFUNCTION) {
            lua_pushboolean(L, false);
            return 1;
        }

        const void* targetFn = lua_topointer(L, 1);

        std::lock_guard<std::mutex> lock(hooksMutex);
        for (size_t i = 0; i < OnSharedReceiveCallbacks.size(); i++) {
            lua_getref(L, OnSharedReceiveCallbacks[i].ref);
            const void* refFn = lua_topointer(L, -1);
            lua_pop(L, 1);

            if (refFn && refFn == targetFn) {
                int removedRef = OnSharedReceiveCallbacks[i].ref;
                lua_unref(L, removedRef);
                OnSharedReceiveCallbacks.erase(OnSharedReceiveCallbacks.begin() + i);
                hasReceiveHooks.store(!OnSharedReceiveCallbacks.empty(), std::memory_order_relaxed);

                char buf[128];
                sprintf_s(buf, "[Raknet] remove_receive_hook ref=%d remaining=%zu",
                    removedRef, OnSharedReceiveCallbacks.size());
                OutputDebugStringA(buf);

                lua_pushboolean(L, true);
                return 1;
            }
        }

        lua_pushboolean(L, false);
        return 1;
    }

    int raknet_getpacketlog(lua_State* L)
    {
        auto snap = SnapshotLog();
        lua_newtable(L);
        int idx = 1;

        for (auto& e : snap) {
            lua_newtable(L);

            lua_pushinteger(L, (lua_Integer)e.seq);
            lua_setfield(L, -2, ("Seq"));

            lua_pushinteger(L, (int)e.id);
            lua_setfield(L, -2, ("Id"));

            lua_pushinteger(L, (int)e.itemId);
            lua_setfield(L, -2, ("ItemId"));

            lua_pushstring(L, ItemTypeName(e.itemId));
            lua_setfield(L, -2, ("ItemName"));

            lua_pushinteger(L, (int)e.priority);
            lua_setfield(L, -2, ("Priority"));

            lua_pushinteger(L, (int)e.reliability);
            lua_setfield(L, -2, ("Reliability"));

            lua_pushinteger(L, (int)(unsigned char)e.channel);
            lua_setfield(L, -2, ("Channel"));

            lua_pushinteger(L, (int)e.size);
            lua_setfield(L, -2, ("Size"));

            lua_pushboolean(L, e.blocked);
            lua_setfield(L, -2, ("Blocked"));

            if (!e.summary.empty())
                lua_pushstring(L, e.summary.c_str());
            else
                lua_pushstring(L, ItemTypeName(e.itemId));
            lua_setfield(L, -2, ("Summary"));

            lua_newtable(L);
            uint32_t showSize = static_cast<uint32_t>((std::min)((size_t)e.size, (size_t)64));
            for (uint32_t i = 0; i < showSize; i++) {
                lua_pushinteger(L, (int)e.bytes[i]);
                lua_rawseti(L, -2, i + 1);
            }
            lua_setfield(L, -2, ("Bytes"));

            lua_rawseti(L, -2, idx++);
        }

        return 1;
    }

    int raknet_clearpacketlog(lua_State* L)
    {
        ClearLog();
        return 0;
    }

    int raknet_capturepaused(lua_State* L)
    {
        capturePaused = lua_toboolean(L, 1);
        return 0;
    }

    int raknet_desyncping(lua_State* L)
    {
        desyncPing = lua_toboolean(L, 1);
        return 0;
    }

    int raknet_get_debug_stats(lua_State* L)
    {
        lua_newtable(L);
        auto setu64 = [&](const char* k, uint64_t v) {
            lua_pushnumber(L, (double)v);
            lua_setfield(L, -2, k);
        };
        setu64("sends_seen",      g_statSendsSeen.load(std::memory_order_relaxed));
        setu64("rakpeer_sends",   g_statRakPeerSends.load(std::memory_order_relaxed));
        setu64("rbxconn_sends",   g_statRbxConnSends.load(std::memory_order_relaxed));
        setu64("conns_hooked",    g_statConnsHooked.load(std::memory_order_relaxed));
        setu64("hooks_run",       g_statHooksRun.load(std::memory_order_relaxed));
        setu64("rules_built",     g_statRulesBuilt.load(std::memory_order_relaxed));
        setu64("replay_applied",  g_statReplayApplied.load(std::memory_order_relaxed));
        setu64("blocked",         g_statBlocked.load(std::memory_order_relaxed));
        lua_pushinteger(L, g_statLastRulePid.load(std::memory_order_relaxed));
        lua_setfield(L, -2, "last_rule_pid");

        lua_newtable(L);
        for (int i = 0; i < 256; i++) {
            uint64_t seen = g_statPerIdSeen[i].load(std::memory_order_relaxed);
            uint64_t rep = g_statPerIdReplay[i].load(std::memory_order_relaxed);
            if (seen == 0 && rep == 0) continue;
            lua_newtable(L);
            lua_pushnumber(L, (double)seen); lua_setfield(L, -2, "seen");
            lua_pushnumber(L, (double)rep);  lua_setfield(L, -2, "replay");
            lua_rawseti(L, -2, i);
        }
        lua_setfield(L, -2, "per_id");

        lua_newtable(L);
        {
            std::lock_guard<std::mutex> lk(g_ruleMutex);
            ULONGLONG now = GetTickCount64();
            for (int i = 0; i < 256; i++) {
                const ReplayRule& r = g_rules[i];
                if (!r.active) continue;
                lua_newtable(L);
                lua_pushboolean(L, r.block);       lua_setfield(L, -2, "block");
                lua_pushboolean(L, r.fullReplace); lua_setfield(L, -2, "full_replace");
                lua_pushinteger(L, (int)r.patch.size()); lua_setfield(L, -2, "patch_bytes");
                lua_pushinteger(L, (int)r.full.size());  lua_setfield(L, -2, "full_size");
                lua_pushnumber(L, (double)(now - r.updatedTick)); lua_setfield(L, -2, "age_ms");
                lua_rawseti(L, -2, i);
            }
        }
        lua_setfield(L, -2, "rules");

        return 1;
    }


    static int64_t SafeCallOriginalSend(uintptr_t peer, uint8_t* mem, PacketPriority priority, PacketReliability reliability, char channel)
    {
        int64_t sysIdBuf[8]{};
        __try {
            return original_raknet_send(
                reinterpret_cast<int64_t*>(peer),
                reinterpret_cast<int64_t*>(mem),
                priority,
                reliability,
                channel,
                sysIdBuf,
                true,
                0,
                0
            );
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            return 0;
        }
    }

    bool SendRawPacket(const uint8_t* data, uint32_t size, PacketPriority priority,
                       PacketReliability reliability, char channel)
    {
        if (enabled.load(std::memory_order_relaxed))
            hookRequested.store(true, std::memory_order_relaxed);

        if ((!RakPeer_instance || !original_raknet_send) && enabled.load(std::memory_order_relaxed))
        {
            if (uintptr_t peerJob = TaskScheduler::GetJobByTypeName(Offsets::Raknet::JobNameSend, 0))
                InitializeHook(peerJob);
        }

        if (!RakPeer_instance || !original_raknet_send) {
            OutputDebugStringA(("[Raknet] SendRawPacket: RakPeer not initialized"));
            return false;
        }

        if (!data || size == 0) {
            OutputDebugStringA(("[Raknet] SendRawPacket: empty data"));
            return false;
        }

        if (hasSendHooks.load(std::memory_order_relaxed)) {
            std::lock_guard<std::mutex> hlock(hooksMutex);
            if (!OnSharedSendCallbacks.empty()) {
                auto refs = CollectRefs(OnSharedSendCallbacks);
                std::lock_guard<std::mutex> lock(callbackQueueMutex);
                for (int ref : refs) {
                    QueuedCallback qc;
                    qc.ref = ref;
                    qc.data.assign(data, data + size);
                    qc.size = size;
                    qc.priority = priority;
                    qc.reliability = reliability;
                    qc.orderingChannel = channel;
                    qc.isSend = true;
                    callbackQueue.push_back(std::move(qc));
                }
            }
        }

        const size_t kBSOffset = 0x20;
        const size_t kDataOffset = 0x60;
        const size_t kTotalSize = kDataOffset + size;

        uint8_t* mem = (uint8_t*)VirtualAlloc(NULL, kTotalSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!mem) return false;

        memset(mem, 0, kTotalSize);

        uint8_t* dataBuf = mem + kDataOffset;
        memcpy(dataBuf, data, size);

        *reinterpret_cast<uint8_t**>(mem + kBSOffset + 0x10) = dataBuf;
        *reinterpret_cast<uint32_t*>(mem + kBSOffset + 0x18) = size * 8;
        *reinterpret_cast<uint32_t*>(mem + kBSOffset + 0x20) = 0;
        *reinterpret_cast<uint32_t*>(mem + kBSOffset + 0x24) = size * 8;
        *reinterpret_cast<uint32_t*>(mem + kBSOffset + 0x28) = size * 8;
        *reinterpret_cast<uint32_t*>(mem + kBSOffset + 0x30) = size;
        *reinterpret_cast<uintptr_t*>(mem) = (uintptr_t)(mem + kBSOffset);

        int64_t result = SafeCallOriginalSend(RakPeer_instance, mem, priority, reliability, channel);

        VirtualFree(mem, 0, MEM_RELEASE);

        char buf[128];
        sprintf_s(buf, ("[Raknet] SendRawPacket: %u bytes, result=%lld"), size, (long long)result);
        OutputDebugStringA(buf);

        return result != 0;
    }

    int raknet_send_raw(lua_State* L)
    {
        size_t dataLen = 0;
        const char* data = nullptr;
        std::string bufferCopy;

        if (lua_type(L, 1) != LUA_TSTRING)
        {
            lua_getglobal(L, ("buffer"));
            if (lua_istable(L, -1))
            {
                lua_getfield(L, -1, ("tostring"));
                if (lua_isfunction(L, -1))
                {
                    lua_pushvalue(L, 1);
                    if (lua_pcall(L, 1, 1, 0) == LUA_OK && lua_isstring(L, -1))
                    {
                        bufferCopy = lua_tostring(L, -1);
                        data = bufferCopy.data();
                        dataLen = bufferCopy.size();
                    }
                    lua_pop(L, 1);
                }
                else
                {
                    lua_pop(L, 1);
                }
                lua_pop(L, 1);
            }
            else
            {
                lua_pop(L, 1);
            }
        }

        if (!data)
            data = luaL_checklstring(L, 1, &dataLen);

        int priority = (int)luaL_optinteger(L, 2, HIGH_PRIORITY);
        int reliability = (int)luaL_optinteger(L, 3, RELIABLE_ORDERED);
        int channel = (int)luaL_optinteger(L, 4, 0);

        if (dataLen == 0) {
            luaL_error(L, ("raknet.send: empty packet data"));
            return 0;
        }

        bool ok = SendRawPacket(
            reinterpret_cast<const uint8_t*>(data),
            (uint32_t)dataLen,
            (PacketPriority)priority,
            (PacketReliability)reliability,
            (char)channel
        );

        lua_pushboolean(L, ok);
        return 1;
    }

    int raknet_receive(lua_State* L)
    {
        size_t dataLen = 0;
        const char* data = nullptr;
        std::string bufferCopy;

        if (lua_type(L, 1) != LUA_TSTRING)
        {
            lua_getglobal(L, ("buffer"));
            if (lua_istable(L, -1))
            {
                lua_getfield(L, -1, ("tostring"));
                if (lua_isfunction(L, -1))
                {
                    lua_pushvalue(L, 1);
                    if (lua_pcall(L, 1, 1, 0) == LUA_OK && lua_isstring(L, -1))
                    {
                        bufferCopy = lua_tostring(L, -1);
                        data = bufferCopy.data();
                        dataLen = bufferCopy.size();
                    }
                    lua_pop(L, 1);
                }
                else
                {
                    lua_pop(L, 1);
                }
                lua_pop(L, 1);
            }
            else
            {
                lua_pop(L, 1);
            }
        }

        if (!data)
            data = luaL_checklstring(L, 1, &dataLen);

        if (!data || dataLen == 0)
        {
            lua_pushboolean(L, false);
            return 1;
        }

        int priority = (int)luaL_optinteger(L, 2, MEDIUM_PRIORITY);
        int reliability = (int)luaL_optinteger(L, 3, RELIABLE_ORDERED);
        int channel = (int)luaL_optinteger(L, 4, 0);

        const uint8_t* bytes = reinterpret_cast<const uint8_t*>(data);
        uint8_t packetId = bytes[0];
        uint8_t itemId = dataLen > 1 ? bytes[1] : 0;

        if (!capturePaused)
            RecordPacket(packetId, itemId, (uint32_t)(dataLen * 8), (PacketPriority)priority,
                (PacketReliability)reliability, (char)channel, (uint32_t)dataLen, bytes, false, 0);

        bool queued = false;
        if (hasReceiveHooks.load(std::memory_order_relaxed)) {
            std::lock_guard<std::mutex> hlock(hooksMutex);
            if (!OnSharedReceiveCallbacks.empty()) {
                std::lock_guard<std::mutex> lock(callbackQueueMutex);
                for (auto& cb : OnSharedReceiveCallbacks) {
                    if (cb.packetId >= 0 && cb.packetId != (int)packetId)
                        continue;

                    QueuedCallback qc;
                    qc.ref = cb.ref;
                    qc.data.assign(bytes, bytes + dataLen);
                    qc.size = (uint32_t)dataLen;
                    qc.priority = (PacketPriority)priority;
                    qc.reliability = (PacketReliability)reliability;
                    qc.orderingChannel = (char)channel;
                    qc.isSend = false;
                    callbackQueue.push_back(std::move(qc));
                    queued = true;
                }
            }
        }

        lua_pushboolean(L, queued);
        return 1;
    }


    static LuaBitStream* checkBitStream(lua_State* L, int idx = 1) {
        return (LuaBitStream*)luaL_checkudata(L, idx, ("RakBitStream"));
    }

    static int bitstream_gc(lua_State* L) {
        LuaBitStream* bs = checkBitStream(L);
        bs->~LuaBitStream();
        return 0;
    }

    int raknet_bitstream_new(lua_State* L) {
        LuaBitStream* bs = (LuaBitStream*)lua_newuserdata(L, sizeof(LuaBitStream));
        new (bs) LuaBitStream();

        luaL_getmetatable(L, ("RakBitStream"));
        lua_setmetatable(L, -2);
        return 1;
    }

    int raknet_bitstream_write(lua_State* L) {
        LuaBitStream* bs = checkBitStream(L);
        size_t len = 0;
        const char* data = luaL_checklstring(L, 2, &len);
        bs->buffer.insert(bs->buffer.end(), data, data + len);
        return 0;
    }

    int raknet_bitstream_writestring(lua_State* L) {
        LuaBitStream* bs = checkBitStream(L);
        size_t len = 0;
        const char* data = luaL_checklstring(L, 2, &len);

        uint32_t val = (uint32_t)len;
        while (val >= 0x80) {
            bs->buffer.push_back((uint8_t)(val | 0x80));
            val >>= 7;
        }
        bs->buffer.push_back((uint8_t)val);

        bs->buffer.insert(bs->buffer.end(), data, data + len);
        return 0;
    }

    int raknet_bitstream_writeu8(lua_State* L) {
        LuaBitStream* bs = checkBitStream(L);
        uint8_t v = (uint8_t)luaL_checkinteger(L, 2);
        bs->buffer.push_back(v);
        return 0;
    }

    int raknet_bitstream_writeu16(lua_State* L) {
        LuaBitStream* bs = checkBitStream(L);
        uint16_t v = (uint16_t)luaL_checkinteger(L, 2);
        bs->buffer.push_back((uint8_t)(v & 0xFF));
        bs->buffer.push_back((uint8_t)((v >> 8) & 0xFF));
        return 0;
    }

    int raknet_bitstream_writeu32(lua_State* L) {
        LuaBitStream* bs = checkBitStream(L);
        uint32_t v = (uint32_t)luaL_checkinteger(L, 2);
        bs->buffer.push_back((uint8_t)(v));
        bs->buffer.push_back((uint8_t)(v >> 8));
        bs->buffer.push_back((uint8_t)(v >> 16));
        bs->buffer.push_back((uint8_t)(v >> 24));
        return 0;
    }

    int raknet_bitstream_writef32(lua_State* L) {
        LuaBitStream* bs = checkBitStream(L);
        float v = (float)luaL_checknumber(L, 2);
        uint32_t iv;
        memcpy(&iv, &v, 4);
        bs->buffer.push_back((uint8_t)(iv));
        bs->buffer.push_back((uint8_t)(iv >> 8));
        bs->buffer.push_back((uint8_t)(iv >> 16));
        bs->buffer.push_back((uint8_t)(iv >> 24));
        return 0;
    }

    int raknet_bitstream_writef64(lua_State* L) {
        LuaBitStream* bs = checkBitStream(L);
        double v = luaL_checknumber(L, 2);
        uint64_t iv;
        memcpy(&iv, &v, 8);
        for (int i = 0; i < 8; i++)
            bs->buffer.push_back((uint8_t)((iv >> (i * 8)) & 0xFF));
        return 0;
    }

    int raknet_bitstream_clear(lua_State* L) {
        LuaBitStream* bs = checkBitStream(L);
        bs->buffer.clear();
        bs->sent = false;
        return 0;
    }

    int raknet_bitstream_getlength(lua_State* L) {
        LuaBitStream* bs = checkBitStream(L);
        lua_pushinteger(L, (lua_Integer)bs->buffer.size());
        return 1;
    }

    int raknet_bitstream_send(lua_State* L) {
        LuaBitStream* bs = checkBitStream(L);

        if (bs->buffer.empty()) {
            luaL_error(L, ("BitStream:Send â€” buffer is empty"));
            return 0;
        }

        int priority = (int)luaL_optinteger(L, 2, HIGH_PRIORITY);
        int reliability = (int)luaL_optinteger(L, 3, RELIABLE_ORDERED);
        int channel = (int)luaL_optinteger(L, 4, 0);

        bool ok = SendRawPacket(
            bs->buffer.data(),
            (uint32_t)bs->buffer.size(),
            (PacketPriority)priority,
            (PacketReliability)reliability,
            (char)channel
        );

        lua_pushboolean(L, ok);
        return 1;
    }

    int raknet_bitstream_tostring(lua_State* L) {
        LuaBitStream* bs = checkBitStream(L);
        lua_pushlstring(L, reinterpret_cast<const char*>(bs->buffer.data()), (int)bs->buffer.size());
        return 1;
    }

    int rakensend_bitstream(lua_State* L) {
        LuaBitStream* bs = checkBitStream(L);

        if (bs->buffer.empty()) {
            luaL_error(L, ("raknet.Send â€” BitStream is empty"));
            return 0;
        }

        int priority = (int)luaL_optinteger(L, 2, HIGH_PRIORITY);
        int reliability = (int)luaL_optinteger(L, 3, RELIABLE_ORDERED);
        int channel = (int)luaL_optinteger(L, 4, 0);

        bool ok = SendRawPacket(
            bs->buffer.data(),
            (uint32_t)bs->buffer.size(),
            (PacketPriority)priority,
            (PacketReliability)reliability,
            (char)channel
        );

        lua_pushboolean(L, ok);
        return 1;
    }


    struct PacketContextUD {
        uint8_t* bytes;
        uint32_t size;
        PacketPriority priority;
        PacketReliability reliability;
        char orderingChannel;
        bool blocked;
        bool modified;
        std::vector<uint8_t> modifiedBytes;
    };

    static int pktctx_block(lua_State* L)
    {
        PacketContextUD* ctx = (PacketContextUD*)lua_touserdata(L, 1);
        if (ctx)
            ctx->blocked = true;
        return 0;
    }

    static int pktctx_index(lua_State* L)
    {
        PacketContextUD* ctx = (PacketContextUD*)lua_touserdata(L, 1);
        const char* key = luaL_checkstring(L, 2);
        if (!ctx || !key) { lua_pushnil(L); return 1; }

        if (strcmp(key, ("Block")) == 0) {
            lua_pushcfunction(L, pktctx_block, ("RaknetPacketCtx.Block"));
            return 1;
        }

        if (strcmp(key, ("Size")) == 0 || strcmp(key, ("Length")) == 0)
            lua_pushinteger(L, ctx->size);
        else if (strcmp(key, ("Id")) == 0 || strcmp(key, ("PacketId")) == 0)
            lua_pushinteger(L, ctx->size >= 1 ? (int)ctx->bytes[0] : 0);
        else if (strcmp(key, ("ItemId")) == 0)
            lua_pushinteger(L, ctx->size >= 2 ? (int)ctx->bytes[1] : 0);
        else if (strcmp(key, ("Priority")) == 0)
            lua_pushinteger(L, (int)ctx->priority);
        else if (strcmp(key, ("Reliability")) == 0)
            lua_pushinteger(L, (int)ctx->reliability);
        else if (strcmp(key, ("OrderingChannel")) == 0)
            lua_pushinteger(L, (int)(unsigned char)ctx->orderingChannel);
        else if (strcmp(key, ("Blocked")) == 0)
            lua_pushboolean(L, ctx->blocked);
        else if (strcmp(key, ("Modified")) == 0)
            lua_pushboolean(L, ctx->modified);
        else if (strcmp(key, ("Bytes")) == 0) {
            lua_newtable(L);
            uint32_t show = ctx->modified ? (uint32_t)ctx->modifiedBytes.size() : ctx->size;
            const uint8_t* src = ctx->modified ? ctx->modifiedBytes.data() : ctx->bytes;
            for (uint32_t i = 0; i < show; i++) {
                lua_pushinteger(L, (int)src[i]);
                lua_rawseti(L, -2, i + 1);
            }
        }
        else if (strcmp(key, ("AsString")) == 0) {
            if (ctx->modified)
                lua_pushlstring(L, (const char*)ctx->modifiedBytes.data(), (int)ctx->modifiedBytes.size());
            else
                lua_pushlstring(L, (const char*)ctx->bytes, ctx->size);
        }
        else if (strcmp(key, ("AsBuffer")) == 0) {
            if (ctx->modified) {
                void* buf = lua_newbuffer(L, (int)ctx->modifiedBytes.size());
                memcpy(buf, ctx->modifiedBytes.data(), ctx->modifiedBytes.size());
            } else {
                void* buf = lua_newbuffer(L, ctx->size);
                memcpy(buf, ctx->bytes, ctx->size);
            }
        }
        else lua_pushnil(L);

        return 1;
    }

    static int pktctx_newindex(lua_State* L)
    {
        PacketContextUD* ctx = (PacketContextUD*)lua_touserdata(L, 1);
        const char* key = luaL_checkstring(L, 2);
        if (!ctx || !key) return 0;

        if (strcmp(key, ("Blocked")) == 0) {
            ctx->blocked = lua_toboolean(L, 3) != 0;
        }
        else if (strcmp(key, ("Bytes")) == 0) {
            if (lua_istable(L, 3)) {
                int len = (int)lua_objlen(L, 3);
                ctx->modifiedBytes.resize(len);
                for (int i = 0; i < len; i++) {
                    lua_rawgeti(L, 3, i + 1);
                    ctx->modifiedBytes[i] = (uint8_t)lua_tointeger(L, -1);
                    lua_pop(L, 1);
                }
                ctx->modified = true;
            }
            else if (lua_isstring(L, 3)) {
                size_t len = 0;
                const char* s = lua_tolstring(L, 3, &len);
                ctx->modifiedBytes.assign((const uint8_t*)s, (const uint8_t*)s + len);
                ctx->modified = true;
            }
        }
        else if (strcmp(key, ("AsString")) == 0) {
            if (lua_isstring(L, 3)) {
                size_t len = 0;
                const char* s = lua_tolstring(L, 3, &len);
                ctx->modifiedBytes.assign((const uint8_t*)s, (const uint8_t*)s + len);
                ctx->modified = true;
            }
        }
        else if (strcmp(key, ("Size")) == 0) {
            ctx->size = (uint32_t)lua_tointeger(L, 3);
        }
        else if (strcmp(key, ("Priority")) == 0) {
            ctx->priority = (PacketPriority)lua_tointeger(L, 3);
        }
        else if (strcmp(key, ("Reliability")) == 0) {
            ctx->reliability = (PacketReliability)lua_tointeger(L, 3);
        }
        else if (strcmp(key, ("OrderingChannel")) == 0) {
            ctx->orderingChannel = (char)lua_tointeger(L, 3);
        }

        return 0;
    }

    static int pktctx_gc(lua_State* L)
    {
        PacketContextUD* ctx = (PacketContextUD*)lua_touserdata(L, 1);
        if (ctx) ctx->~PacketContextUD();
        return 0;
    }

    void RegisterPacketContextMeta(lua_State* L)
    {
        if (luaL_newmetatable(L, ("RaknetPacketCtx"))) {
            lua_pushcfunction(L, pktctx_index, ("RaknetPacketCtx.__index"));
            lua_setfield(L, -2, ("__index"));

            lua_pushcfunction(L, pktctx_newindex, ("RaknetPacketCtx.__newindex"));
            lua_setfield(L, -2, ("__newindex"));

            lua_pushcfunction(L, pktctx_gc, ("RaknetPacketCtx.__gc"));
            lua_setfield(L, -2, ("__gc"));
        }
        lua_pop(L, 1);
    }

    void ResetHook(bool restoreEngineVtables)
    {
        if (restoreEngineVtables && RakPeer_instance && original_vftable_saved && CheckMemory(RakPeer_instance)) {
            *reinterpret_cast<void***>(RakPeer_instance) = original_vftable_saved;
        }
        if (restoreEngineVtables)
        {
            delete[] current_vftable;
            original_raknet_send = nullptr;
            original_raknet_receive = nullptr;
        }
        current_vftable = nullptr;
        original_vftable_saved = nullptr;
        hooked = false;
        RakPeer_instance = 0;

        if (restoreEngineVtables && RbxConn_instance && rbxconn_orig_vftable && CheckMemory(RbxConn_instance)) {
            *reinterpret_cast<void***>(RbxConn_instance) = rbxconn_orig_vftable;
        }
        if (restoreEngineVtables)
        {
            delete[] rbxconn_new_vftable;
            original_rbx_sendraw = nullptr;
            original_rbx_send = nullptr;
        }
        rbxconn_new_vftable = nullptr;
        rbxconn_orig_vftable = nullptr;
        rbxConnHooked = false;
        RbxConn_instance = 0;

        desyncing = false;
        desyncPing = false;
        hookRequested.store(false, std::memory_order_relaxed);
        hasSendHooks.store(false, std::memory_order_relaxed);
        hasReceiveHooks.store(false, std::memory_order_relaxed);
        {
            std::lock_guard<std::mutex> lock(callbackQueueMutex);
            callbackQueue.clear();
        }
        {
            std::lock_guard<std::mutex> lock(hooksMutex);
            OnSharedSendCallbacks.clear();
            OnSharedReceiveCallbacks.clear();
        }
    }

    void SyncEnabled()
    {
        enabled.store(true, std::memory_order_relaxed);
    }

    template <lua_CFunction Function>
    static int Gated(lua_State* L)
    {
        if (!enabled.load(std::memory_order_relaxed))
        {
            lua_getglobal(L, "warn");
            if (lua_isfunction(L, -1))
            {
                lua_pushstring(L, "Raknet Is Disabled Enable It In Settings");
                lua_call(L, 1, 0);
            }
            else
                lua_pop(L, 1);
            return 0;
        }
        return Function(L);
    }

    void register_lib(lua_State* L)
    {
        funcnameinc = 0;
        desyncing = false;
        hasSendHooks.store(false, std::memory_order_relaxed);
        hasReceiveHooks.store(false, std::memory_order_relaxed);

        RegisterPacketContextMeta(L);

        {
            std::lock_guard<std::mutex> lock(callbackQueueMutex);
            callbackQueue.clear();
        }
        {
            std::lock_guard<std::mutex> lock(hooksMutex);
            for (auto& cb : OnSharedSendCallbacks)
            {
                if (cb.L == L && cb.ref != LUA_NOREF)
                    lua_unref(L, cb.ref);
            }
            OnSharedSendCallbacks.clear();

            for (auto& cb : OnSharedReceiveCallbacks)
            {
                if (cb.L == L && cb.ref != LUA_NOREF)
                    lua_unref(L, cb.ref);
            }
            OnSharedReceiveCallbacks.clear();
        }

        luaL_newmetatable(L, ("RakBitStream"));
        lua_pushcfunction(L, bitstream_gc, ("RakBitStream.__gc"));
        lua_setfield(L, -2, ("__gc"));

        lua_newtable(L);
        Utils::AddTableFunction(L, ("Write"), Gated<raknet_bitstream_write>);
        Utils::AddTableFunction(L, ("WriteString"), Gated<raknet_bitstream_writestring>);
        Utils::AddTableFunction(L, ("WriteU8"), Gated<raknet_bitstream_writeu8>);
        Utils::AddTableFunction(L, ("WriteU16"), Gated<raknet_bitstream_writeu16>);
        Utils::AddTableFunction(L, ("WriteU32"), Gated<raknet_bitstream_writeu32>);
        Utils::AddTableFunction(L, ("WriteFloat"), Gated<raknet_bitstream_writef32>);
        Utils::AddTableFunction(L, ("WriteDouble"), Gated<raknet_bitstream_writef64>);
        Utils::AddTableFunction(L, ("Clear"), Gated<raknet_bitstream_clear>);
        Utils::AddTableFunction(L, ("GetLength"), Gated<raknet_bitstream_getlength>);
        Utils::AddTableFunction(L, ("Send"), Gated<raknet_bitstream_send>);
        Utils::AddTableFunction(L, ("ToString"), Gated<raknet_bitstream_tostring>);
        lua_setfield(L, -2, ("__index"));
        lua_pop(L, 1);

        lua_newtable(L);

        Utils::AddTableFunction(L, ("desync"), Gated<raknet_desync>);
        Utils::AddTableFunction(L, ("add_send_hook"), Gated<raknet_add_send_hook>);
        Utils::AddTableFunction(L, ("addsendhook"), Gated<raknet_add_send_hook>);
        Utils::AddTableFunction(L, ("remove_send_hook"), Gated<raknet_remove_send_hook>);
        Utils::AddTableFunction(L, ("removesendhook"), Gated<raknet_remove_send_hook>);
        Utils::AddTableFunction(L, ("add_receive_hook"), Gated<raknet_add_receive_hook>);
        Utils::AddTableFunction(L, ("addreceivehook"), Gated<raknet_add_receive_hook>);
        Utils::AddTableFunction(L, ("remove_receive_hook"), Gated<raknet_remove_receive_hook>);
        Utils::AddTableFunction(L, ("removereceivehook"), Gated<raknet_remove_receive_hook>);
        Utils::AddTableFunction(L, ("getpacketlog"), Gated<raknet_getpacketlog>);
        Utils::AddTableFunction(L, ("clearpacketlog"), Gated<raknet_clearpacketlog>);
        Utils::AddTableFunction(L, ("capturepaused"), Gated<raknet_capturepaused>);
        Utils::AddTableFunction(L, ("desyncping"), Gated<raknet_desyncping>);
        Utils::AddTableFunction(L, ("get_debug_stats"), Gated<raknet_get_debug_stats>);
        Utils::AddTableFunction(L, ("getdebugstats"), Gated<raknet_get_debug_stats>);

        Utils::AddTableFunction(L, ("send"), Gated<raknet_send_raw>);
        Utils::AddTableFunction(L, ("receive"), Gated<raknet_receive>);
        Utils::AddTableFunction(L, ("Send"), Gated<rakensend_bitstream>);

        lua_newtable(L);
        Utils::AddTableFunction(L, ("new"), Gated<raknet_bitstream_new>);
        lua_setfield(L, -2, ("BitStream"));

        lua_setglobal(L, ("raknet"));

        Utils::AddFunction(L, ("add_send_hook"), Gated<raknet_add_send_hook>);
        Utils::AddFunction(L, ("remove_send_hook"), Gated<raknet_remove_send_hook>);
        Utils::AddFunction(L, ("add_receive_hook"), Gated<raknet_add_receive_hook>);
        Utils::AddFunction(L, ("remove_receive_hook"), Gated<raknet_remove_receive_hook>);
    }
}
