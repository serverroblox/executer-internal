#pragma once
#include <Windows.h>
#include <cstdint>
#include <memory>

#define Rebase(Address) ((Address) == 0 ? uintptr_t{0} : ((Address) + reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr))))

struct LookupResult
{
    std::uint32_t index;
    std::uint8_t missing;
    std::uint8_t reserved[3];
};

struct lua_State;
struct YieldState;
struct YieldingLuaThread;

struct alignas(16) BytecodeSpan { const char* data; std::size_t size; };
static_assert(sizeof(BytecodeSpan) == 0x10);
using LuaVMLoad_t = int32_t(__fastcall*)(lua_State*, const BytecodeSpan*, const char*, int32_t);

namespace Offsets {
    const uintptr_t Print = Rebase(0x1DA7660);
    const uintptr_t OpcodeLookupTable = Rebase(0x77E8950);
    constexpr unsigned OpcodeWireMultiplier = 227;
    const uintptr_t TaskDefer = Rebase(0x21ABEA0);
    const uintptr_t GetLuaStateForInstance = Rebase(0x2018BE0);
    const uintptr_t luaF_freeproto = Rebase(0x25527C0);

    namespace Luau
    {
        const uintptr_t LuaO_NilObject = Rebase(0x6C1B2B8);
        const uintptr_t LuaH_DummyNode = Rebase(0x6C1B170);
        const uintptr_t LuaD_Throw = Rebase(0x24C7210);
        const uintptr_t Luau_Execute = Rebase(0x24F78E0);
        const uintptr_t LuaVM_Load = Rebase(0x200D1B0);
    }

    namespace Signals
    {
        const uintptr_t FireTouchInterest = Rebase(0x155F4B0);
        const uintptr_t StrictFilter = 0x30B8;
        const uintptr_t EventWhitelist = 0x38;
        const uintptr_t DisconnectConnect = Rebase(0x1F6C6E0); // non appele
    }

    namespace Flags
    {
        inline const uintptr_t FireMouseClick = Rebase(0x47306E0);
        inline const uintptr_t FireRightMouseClick = Rebase(0x4730880);
        inline const uintptr_t FireMouseHoverEnter = Rebase(0x4731C50);
        inline const uintptr_t FireMouseHoverLeave = Rebase(0x4731DF0);
        inline const uintptr_t FireProximityPrompt = Rebase(0x3B5BC10);
        const uintptr_t TaskSchedulerTargetFps = Rebase(0x86DBE98);
        const uintptr_t Registry = Rebase(0x8B03AD8);
        const uintptr_t ValueGetSetIntVftable = Rebase(0x7679CC8);
        const uintptr_t ValueGetSetDynamicIntVftable = Rebase(0x7679DE0);
        const uintptr_t ValueGetSetStringVftable = Rebase(0x7679A98);
        const uintptr_t ValueGetSetBoolVftable = Rebase(0x7679980);
        const uintptr_t ValueGetSetDynamicBoolVftable = Rebase(0x7679868);
        namespace Reg {
            constexpr uintptr_t ListHead = 0x8;
            constexpr uintptr_t NodeNext = 0x0;
            constexpr uintptr_t NodeKey = 0x10;
            constexpr uintptr_t NodeEntry = 0x30;
            constexpr uintptr_t EntryStorage = 0x20;
            constexpr size_t MaxFlags = 65536;
        }
    }

    namespace DataModel
    {
        const uintptr_t InstanceSubobject = 0x1F0; // MANQUANT dans hyperion_win_live.txt
        const uintptr_t ScriptContext = 0x440; // MANQUANT dans hyperion_win_live.txt (non utilise)
        const uintptr_t Children = 0x70;
        const uintptr_t PlaceId = 0x1A8;
        const uintptr_t GameLoaded = 0x5D0; // MANQUANT dans hyperion_win_live.txt (non utilise)
        const uintptr_t ClassDescriptor = 0x18;

        const uintptr_t FakeDataModelToDataModel = 0x1F8;
        const uintptr_t FakeDataModelPointer = Rebase(0x940D350);
    }

    namespace ExtraSpace
    {
        const uintptr_t ScriptContextResume = Rebase(0x20EA0B0);
        const uintptr_t ScriptContextToResume = 0xA60;
        const uintptr_t RequireBypass = 0xB58;
    }

    namespace Identity
    {
        const uintptr_t Identity = Rebase(0x8A92708);
        const uintptr_t GetIdentityStruct = Rebase(0x8840);
    }

    namespace Capabilities
    {
        const uintptr_t GetCapabilities = Rebase(0x1D8EB40); // MANQUANT dans hyperion_win_live.txt (CRITIQUE!)
        const uintptr_t Capabilities = 0x28;
    }

    namespace Scripts
    {
        const uintptr_t LocalScriptByteCode = 0x178;
        const uintptr_t ModuleScriptByteCode = 0x120;
        const uintptr_t BytecodeStringOffset = 0x18;
        const uintptr_t ServerContextFlag = 0x130;

        const uintptr_t Pointer = 0x18;
        const uintptr_t Size = 0x28;
    }

    namespace InstanceBridge
    {
        const uintptr_t Push = Rebase(0x1FFD5A0);
    }

    namespace TaskScheduler
    {
        const uintptr_t TaskSchedulerPtr = Rebase(0x939D9E8);
        const uintptr_t JobStart = 0xC8;
        const uintptr_t JobEnd = 0xD0;
        const uintptr_t JobName = 0x18;
        const uintptr_t JobScriptContext = 0x1C0;
        const uintptr_t JobTypeName = 0xF8;
        const uintptr_t Fps = 0xB0;
    }

    namespace Renderer
    {
        const uintptr_t ViewBase = 0x1E0;
        const uintptr_t Device = 0x10;
        const uintptr_t SwapChain = 0x80;
    }

    namespace ScriptContext
    {
        const uintptr_t RequireBypass = 0xB58;
        const uintptr_t DataModel = 0x100;
    }

    namespace ClassDescriptor
    {
        const uintptr_t GetPropertyData = Rebase(0x34F65F0);
        const uintptr_t NameManagerPtr = Rebase(0x8AFB408);
        const uintptr_t GetProperty = Rebase(0x1DEADE0);
        const uintptr_t PropertyMapOffset = 0x1E8;
        const uintptr_t KTable = Rebase(0x8A62A40);
    }

    namespace Properties
    {
        const uintptr_t CallbackOffsetInDescriptor = 0x88;
        const uintptr_t HolderSelfOffset = 0x38;
        const uintptr_t CallbackOwnerOffset = 0x0;
        const uintptr_t CallbackFunctionOffset = 0x18;
        const uintptr_t LiveThreadRefOffset = 0x10;
        const uintptr_t CallbackThreadOffset = 0x28;
        const uintptr_t LuaStateGlobalOffset = 0x18;
        const uintptr_t FunctionRefIdOffset = 0x34;
        const uintptr_t AlternateHolderAdjustment = 0x1F0;
    }

    namespace signal_offsets
    {
        constexpr uintptr_t signature = 0x60;

        namespace connection
        {
            constexpr uintptr_t next = 0x10;
            constexpr uintptr_t enabled = 0x20;
            constexpr uintptr_t slot_wrapper = 0x30;
            constexpr uintptr_t slot_wrapper_self = 0x38;
        }

        namespace slot_wrapper
        {
            constexpr uintptr_t thread = 0x28;
            constexpr uintptr_t function_id = 0x34;
            constexpr uintptr_t weak_object_ref_fallback = 0x90;
            constexpr uintptr_t weak_object_ref = 0x68;
            constexpr uintptr_t weak_object_ref_legacy = 0x68;
        }

        namespace getter
        {
            constexpr uintptr_t chain = 0x68;
            constexpr uintptr_t self = 0x18;
            constexpr uintptr_t container = 0x50;
            constexpr uintptr_t container_thread = 0x28;
        }
    }

    namespace Connection
    {
        inline constexpr uintptr_t enabled = 0x20;
        inline constexpr uintptr_t next = 0x10;
        inline constexpr uintptr_t slot_wrapper = 0x30;
        inline constexpr uintptr_t slot_wrapper_self = 0x38;
    }

    namespace SlotWrapper
    {
        inline constexpr uintptr_t function_id = 0x34;
        inline constexpr uintptr_t thread = 0x28;
        inline constexpr uintptr_t weak_object_ref = 0x68;
    }

    namespace connection = signal_offsets::connection;
    namespace slot_wrapper = signal_offsets::slot_wrapper;

    namespace signal_slot
    {
        inline constexpr uintptr_t is_once = 0xB5;
    }

    namespace reflections
    {
        const uintptr_t CastArgs = Rebase(0x1F671B0);
    }

    namespace Raknet
    {
        const uintptr_t RakPeer = 0x1E0;
        const uintptr_t PeerVTable = Rebase(0x75B0990);
        constexpr int VTableSlotCount = 128;
        constexpr int SendSlot = 20;
        constexpr int ReceiveSlot = 25;
        constexpr size_t RakPeerVTableSize = VTableSlotCount * sizeof(uintptr_t);
        constexpr int idx_Connect = 13;
        constexpr int idx_Send = SendSlot;
        constexpr int idx_Receive = ReceiveSlot;
        constexpr const char* JobNameSend = "Net Peer Send";
        constexpr const char* JobNameRecv = "Net PacketReceive";
    }

    namespace RbxTransport
    {
        const uintptr_t ConnVTable = Rebase(0x76191C0);
        constexpr int VTableSlotCount = 29;
        constexpr int SendSlot = 7;
        constexpr int SendRawSlot = 6;
        constexpr uint32_t PayloadLenOff = 0x030;
        constexpr uint32_t RawPayloadDataOff = 0x010;
    }

    namespace Instance
    {
        inline constexpr uintptr_t PropertyDescriptorBitFlags = 0xB4;
        inline constexpr uintptr_t Properties = 0x28;
        inline constexpr uintptr_t ClassDescriptor = 0x18;
        inline constexpr uintptr_t Name = 0x68;
        inline constexpr uintptr_t NameString = 0x8;
        inline constexpr uintptr_t Overlap = 0x200;
        inline constexpr uintptr_t Parent = 0x60;
        inline constexpr uintptr_t Children = 0x70;
    }
}

namespace Hyperion {
    inline auto LuaVM_Load = reinterpret_cast<LuaVMLoad_t>(Offsets::Luau::LuaVM_Load);
    inline auto Luau_Execute = (void(__fastcall*)(lua_State*))Offsets::Luau::Luau_Execute;
    inline auto GetLuaStateForInstance = (lua_State * (__fastcall*)(uint64_t, uint64_t*, uint64_t*))Offsets::GetLuaStateForInstance;

    inline auto ScriptContextResume = (uint64_t(__fastcall*)(uint64_t, YieldState*, YieldingLuaThread**, uint32_t, uint8_t, uint64_t))Offsets::ExtraSpace::ScriptContextResume;
    inline auto LuaD_Throw = (void(__fastcall*)(lua_State*, int))Offsets::Luau::LuaD_Throw;

    using TGetIdentityStruct = void* (__fastcall*)(uintptr_t, uint32_t);
    inline uintptr_t GetIdentityStruct(uintptr_t identityData)
    {
        if (!identityData) return 0;
        return reinterpret_cast<uintptr_t>(reinterpret_cast<TGetIdentityStruct>(Offsets::Identity::GetIdentityStruct)(identityData, 1));
    }

    inline __int64 __fastcall GetCapabilities(const int* pIdentity)
    {
        const int id = pIdentity ? *pIdentity : 8;
        switch (id)
        {
        case 0:
        case 1:
        case 2: return 0x0000000000000000LL;
        case 3: return 0x0000000000000008LL; // RobloxScript
        case 4: return 0x0000000000000007LL; // CommandBar (Plugin | LocalUser | WritePlayer)
        case 5: return 0x0000000000000001LL; // Plugin
        case 6: return 0x000000000000000FLL; // ElevatedPlugin
        case 7:
        case 8:
        default: return static_cast<__int64>(0xFFFFFFFFFFFFFFFFULL);
        }
    }
    inline auto PushInstance = (void(__fastcall*)(lua_State*, void*))Offsets::InstanceBridge::Push;

    using InternT = std::uintptr_t(__fastcall*)(std::uintptr_t, const char*);
    using FindBucketT = LookupResult * (__fastcall*)(std::uintptr_t, LookupResult*, const std::uintptr_t*, std::uint32_t);

    inline std::uintptr_t InternName(const char* name)
    {
        const auto function = reinterpret_cast<InternT>(Offsets::ClassDescriptor::GetPropertyData);
        const auto manager = *reinterpret_cast<const uintptr_t*>(Offsets::ClassDescriptor::NameManagerPtr);
        return manager && name ? function(manager, name) : 0;
    }

    namespace Signal
    {
        inline auto FireTouchInterest = (void(__fastcall*)(uintptr_t, uintptr_t, uintptr_t, bool, bool))Offsets::Signals::FireTouchInterest;
    }

    inline auto Print = (uintptr_t(*)(int, const char*, ...))Offsets::Print;

    inline LookupResult* FindBucket(std::uintptr_t table, LookupResult* output, const std::uintptr_t* key, std::uint32_t mode)
    {
        const auto function = reinterpret_cast<FindBucketT>(Offsets::ClassDescriptor::GetProperty);
        return function(table, output, key, mode);
    }

    using fireclick_t = void(__fastcall*)(void* clickDetector, float distance, void* player);
    inline auto FireMouseClick = reinterpret_cast<fireclick_t>(Offsets::Flags::FireMouseClick);
    inline auto FireRightMouseClick = reinterpret_cast<fireclick_t>(Offsets::Flags::FireRightMouseClick);

    using TaskDeferT = int(__fastcall*)(lua_State*);
    inline TaskDeferT TaskDefer = reinterpret_cast<TaskDeferT>(Offsets::TaskDefer);

    using firehover_t = void(__fastcall*)(void* clickDetector, void* player);
    inline auto FireMouseHover = reinterpret_cast<firehover_t>(Offsets::Flags::FireMouseHoverEnter);
    inline auto FireMouseHoverLeave = reinterpret_cast<firehover_t>(Offsets::Flags::FireMouseHoverLeave);
    inline auto FireProximityPrompt = (void(__thiscall*)(uintptr_t))Offsets::Flags::FireProximityPrompt;
    inline auto FireTouchInterest = (void(__fastcall*)(uintptr_t, uintptr_t, uintptr_t, bool, bool))Offsets::Signals::FireTouchInterest;

    inline auto CastArgs = reinterpret_cast<uintptr_t(__fastcall*)(lua_State*, int, void*, bool, int)>(Offsets::reflections::CastArgs);

    namespace InstanceBridge
    {
        inline auto UintPtr = (void(__fastcall*)(lua_State*, std::uintptr_t))Offsets::InstanceBridge::Push;
        inline auto Shared = (void(__fastcall*)(lua_State*, std::shared_ptr<std::uintptr_t*>))Offsets::InstanceBridge::Push;
        inline auto Void = (void(__fastcall*)(lua_State*, void**))Offsets::InstanceBridge::Push;
        inline auto Void2 = (void(__fastcall*)(lua_State*, void*))Offsets::InstanceBridge::Push;
        inline auto Weak = (void(__fastcall*)(lua_State*, std::weak_ptr<std::uintptr_t>))Offsets::InstanceBridge::Push;
    }
}
