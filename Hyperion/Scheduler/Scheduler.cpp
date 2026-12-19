#include "Scheduler.hpp"
#include <Roblox/Environment/Environment.hpp>
#include <Roblox/Environment/Yielding/Yielding.hpp>
#include <Roblox/Hyperion/Execution/Execution.hpp>
#include <Roblox/Hyperion/TaskScheduler/TaskScheduler.hpp>
#include <Roblox/Environment/Libraries/Drawing.hpp>
#include <Roblox/Environment/Libraries/Raknet.hpp>

void Scheduler::Reset()
{
    Shared::lockedStep = true;
    Shared::isInitializedOnGame = false;
    Shared::StateGeneration.fetch_add(1);
    Shared::VoltState = nullptr;
    Shared::RobloxState = nullptr;
    {
        std::lock_guard<std::mutex> lock(Shared::YieldMutex);
        std::queue<std::function<void()>> empty;
        Shared::YieldQueue.swap(empty);
    }
    {
        std::lock_guard<std::mutex> lock(Shared::ExecutionRequestsMutex);
        Shared::ExecutionRequests.clear();
    }
    Drawing::ClearAll();
    Raknet::ResetHook(false);
    Shared::ClientTaskRef = LUA_NOREF;
    Shared::ClientTaskDeferRef = LUA_NOREF;
    Shared::VoltThreadRef = LUA_NOREF;
    Shared::ClientGlobals = nullptr;
}

static bool InitializeGameImpl()
{
    if (Shared::isInitializedOnGame)
        return true;

    Environment::SyncClientLuauFlags();

    uintptr_t ScriptContext =
        TaskScheduler::GetScriptContext(Shared::lastKnownDatamodel);

    if (!ScriptContext)
        return false;
    lua_State* MainThread = nullptr;
    __try { MainThread = TaskScheduler::GetLuaStateForInstance(ScriptContext); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }

    if (!MainThread)
        return false;

    Shared::RobloxState = MainThread;
    Shared::ClientGlobals = Shared::RobloxState->gt;
    Shared::ClientTaskRef = LUA_NOREF;
    Shared::ClientTaskDeferRef = LUA_NOREF;

    lua_getglobal(Shared::RobloxState, "task");
    if (lua_type(Shared::RobloxState, -1) == LUA_TTABLE)
    {
        lua_getfield(Shared::RobloxState, -1, "defer");
        if (lua_type(Shared::RobloxState, -1) == LUA_TFUNCTION)
        {
            Shared::ClientTaskRef = lua_ref(Shared::RobloxState, -2);
            Shared::ClientTaskDeferRef = lua_ref(Shared::RobloxState, -1);
        }
        lua_pop(Shared::RobloxState, 1);
    }
    lua_pop(Shared::RobloxState, 1);

    Shared::VoltState = lua_newthread(Shared::RobloxState);
    if (!Shared::VoltState)
        return false;

    Shared::VoltThreadRef = lua_ref(Shared::RobloxState, -1);
    lua_pop(Shared::RobloxState, 1);

    luaL_sandboxthread(Shared::VoltState);
    Environment::Initialize(Shared::VoltState);

    Shared::isInitializedOnGame = true;

    return true;
}

static bool InitializeGame()
{
    __try
    {
        return InitializeGameImpl();
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        Shared::isInitializedOnGame = false;
        Shared::RobloxState = nullptr;
        Shared::VoltState = nullptr;
        return false;
    }
}

static bool ExecuteGameImpl()
{
    std::string Script;

    {
        std::lock_guard<std::mutex> lock(Shared::ExecutionRequestsMutex);

        if (Shared::VoltState && !Shared::ExecutionRequests.empty())
        {
            Script = std::move(Shared::ExecutionRequests.front());
            Shared::ExecutionRequests.erase(Shared::ExecutionRequests.begin());
        }
    }

    if (!Script.empty())
        Execution::ExecuteScript(Shared::VoltState, std::move(Script));

    static ULONGLONG nextNetworkScan = 0;
    if (Raknet::enabled && !Raknet::hooked && GetTickCount64() >= nextNetworkScan)
    {
        nextNetworkScan = GetTickCount64() + 500;
        if (uintptr_t peerJob = TaskScheduler::GetJobByTypeName(Offsets::Raknet::JobNameSend, 0))
            Raknet::InitializeHook(peerJob);
    }

    if (Shared::VoltState)
        Raknet::ProcessCallbacks(Shared::VoltState);

    Yielding::RunYield();
    return true;
}

static bool ExecuteGame()
{
    __try
    {
        return ExecuteGameImpl();
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

static uintptr_t stepHook(uintptr_t Job, uintptr_t Stats)
{
    if (!Shared::originalStepFunction)
        return 0;

    if (Shared::lockedStep)
        return Shared::originalStepFunction(Job, Stats);

    if (!Shared::isInitializedOnGame)
    {
        if (!InitializeGame())
            return Shared::originalStepFunction(Job, Stats);
    }
    else if (!ExecuteGame())
    {
        return Shared::originalStepFunction(Job, Stats);
    }

    return Shared::originalStepFunction(Job, Stats);
}

LUAU_FASTFLAG(LuauCIProto)

static bool ReadJobVtable(uintptr_t Job, uintptr_t** Out)
{
    __try { *Out = *reinterpret_cast<uintptr_t**>(Job); return *Out != nullptr; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static bool WriteJobVtable(uintptr_t Job, uintptr_t* Vtable)
{
    __try { *reinterpret_cast<uintptr_t**>(Job) = Vtable; return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void Scheduler::TeleportHandler()
{
    while (true)
    {
        Shared::isInitializedOnGame = false;
        Scheduler::Reset();

        uintptr_t DataModel = TaskScheduler::GetDatamodel();
        while (!TaskScheduler::GetGameLoaded(DataModel))
        {
            Sleep(200);
            DataModel = TaskScheduler::GetDatamodel();
        }

        Shared::lastKnownDatamodel = DataModel;

        uintptr_t GameWHSJ = 0;
        while (!(GameWHSJ = TaskScheduler::GetJobByTypeName("WaitingHybridScriptsJob", Shared::lastKnownDatamodel)))
        {
            if (TaskScheduler::GetDatamodel() != Shared::lastKnownDatamodel || !TaskScheduler::GetGameLoaded(Shared::lastKnownDatamodel))
                break;
            Sleep(100);
        }

        if (!GameWHSJ)
        {
            Shared::lastKnownDatamodel = 0;
            continue;
        }

        Shared::lastWHSJ = GameWHSJ;

        Sleep(250);
        if (TaskScheduler::GetDatamodel() != Shared::lastKnownDatamodel)
        {
            Shared::lastKnownDatamodel = 0;
            Shared::lastWHSJ = 0;
            continue;
        }

        constexpr size_t kJobVtableSlots = 64;
        static uintptr_t* s_originalJobVtable = nullptr;

        uintptr_t* jobVFtable = nullptr;
        if (!ReadJobVtable(Shared::lastWHSJ, &jobVFtable))
        {
            Shared::lastKnownDatamodel = 0;
            Shared::lastWHSJ = 0;
            continue;
        }

        const bool alreadyHooked = Shared::ourVFtable != nullptr &&
            static_cast<void*>(jobVFtable) == Shared::ourVFtable;

        if (!alreadyHooked && (Shared::ourVFtable == nullptr || s_originalJobVtable != jobVFtable))
        {
            auto* rawVFtable = new uintptr_t[kJobVtableSlots + 1]{};
            if (Utils::CheckMemory(reinterpret_cast<uintptr_t>(jobVFtable - 1)))
                rawVFtable[0] = jobVFtable[-1];

            uintptr_t* newVFtable = rawVFtable + 1;
            for (size_t i = 0; i < kJobVtableSlots; ++i)
            {
                if (!Utils::CheckMemory(reinterpret_cast<uintptr_t>(jobVFtable + i)))
                    break;
                newVFtable[i] = jobVFtable[i];
            }

            s_originalJobVtable = jobVFtable;
            Shared::originalStepFunction = reinterpret_cast<Shared::JobStep_t>(jobVFtable[8]);
            newVFtable[8] = reinterpret_cast<uintptr_t>(&stepHook);
            Shared::ourVFtable = newVFtable;
        }

        Shared::lockedStep = false;

        if (!WriteJobVtable(Shared::lastWHSJ, static_cast<uintptr_t*>(Shared::ourVFtable)))
        {
            Shared::lastKnownDatamodel = 0;
            Shared::lastWHSJ = 0;
            continue;
        }

        unsigned int tickCount = 0;
        while (true)
        {
            uintptr_t currentDatamodel = TaskScheduler::GetDatamodel();
            if (currentDatamodel != Shared::lastKnownDatamodel || !TaskScheduler::GetGameLoaded(currentDatamodel))
            {
                break;
            }

            if ((tickCount++ % 4) == 0)
            {
                uintptr_t currentWHSJ = TaskScheduler::GetJobByTypeName("WaitingHybridScriptsJob", currentDatamodel);
                if (currentWHSJ && currentWHSJ != Shared::lastWHSJ)
                {
                    break;
                }
            }
            Sleep(200);
        }

        Shared::lockedStep = true;
        if (s_originalJobVtable && Shared::lastWHSJ && Utils::CheckMemory(Shared::lastWHSJ))
        {
            uintptr_t* curVt = nullptr;
            if (ReadJobVtable(Shared::lastWHSJ, &curVt) && curVt == Shared::ourVFtable)
                WriteJobVtable(Shared::lastWHSJ, s_originalJobVtable);
        }
        Shared::lastWHSJ = 0;
        Shared::lastKnownDatamodel = 0;
    }
}
