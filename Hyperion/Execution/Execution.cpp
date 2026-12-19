#include <Roblox/Shared/Shared.hpp>
#include <Roblox/Hyperion/Execution/Execution.hpp>
#include <Roblox/Hyperion/TaskScheduler/TaskScheduler.hpp>
#include <ltable.h>
#include <lstring.h>
#include <cstring>

class BytecodeEncoder : public Luau::BytecodeEncoder
{
	inline void encode(uint32_t* data, size_t count) override
	{
		for (auto i = 0; i < count;)
		{
			uint8_t Opcode = LUAU_INSN_OP(data[i]);
			const auto LookupTable = reinterpret_cast<BYTE*>(Offsets::OpcodeLookupTable);
			uint8_t FinalOpcode = static_cast<uint8_t>(Opcode * Offsets::OpcodeWireMultiplier);
			FinalOpcode = LookupTable[FinalOpcode];

			data[i] = (FinalOpcode) | (data[i] & ~0xFF);
			i += Luau::getOpLength(static_cast<LuauOpcode>(Opcode));
		}
	}
};

std::string Execution::CompileScript(std::string Source)
{
	auto BytecodeEncoding = BytecodeEncoder();
	static const char* CommonGlobals[] = { "Game", "Workspace", "game", "plugin", "script", "shared", "workspace", "_G", "_ENV", nullptr };

	Luau::CompileOptions Options;
	Options.debugLevel = (Source.size() >= 65536) ? 1 : 2;
	Options.optimizationLevel = 1;
	Options.mutableGlobals = CommonGlobals;
	Options.vectorLib = "Vector3";
	Options.vectorCtor = "new";
	Options.vectorType = "Vector3";

	return Luau::compile(Source, Options, {}, &BytecodeEncoding);
}

namespace
{
	uintptr_t* GetProtoCapabilitiesPtr()
	{
		static uintptr_t* HeapCaps = []() -> uintptr_t* {
			void* mem = HeapAlloc(GetProcessHeap(), 0, sizeof(uintptr_t));
			if (mem)
			{
				*static_cast<uintptr_t*>(mem) = MaxCapabilities;
				return static_cast<uintptr_t*>(mem);
			}
			return &MaxCapabilities;
		}();
		return HeapCaps;
	}

	void PushRawGlobal(lua_State* L, LuaTable* Table, const char* Name)
	{
		if (!Table)
		{
			lua_pushnil(L);
			return;
		}

		luaC_threadbarrier(L);
		lua_checkstack(L, 4);
		sethvalue(L, L->top, Table);
		L->top++;

		lua_pushstring(L, Name);
		if (lua_rawget(L, -2) != LUA_TNIL)
		{
			lua_remove(L, -2);
			return;
		}
		lua_pop(L, 1);

		const size_t NameLen = strlen(Name);
		lua_pushnil(L);
		while (lua_next(L, -2) != 0)
		{
			if (lua_type(L, -2) == LUA_TSTRING)
			{
				size_t KeyLen = 0;
				const char* Key = lua_tolstring(L, -2, &KeyLen);
				if (Key && KeyLen == NameLen && memcmp(Key, Name, NameLen) == 0)
				{
					lua_remove(L, -3);
					lua_remove(L, -2);
					return;
				}
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
		lua_pushnil(L);
	}

	struct DispatchState
	{
		lua_State* Thread;
		const char* Bytecode;
		size_t BytecodeSize;
		int LoadStatus;
		int CallStatus;
	};

	bool RunDispatchGuard(DispatchState* State)
	{
		__try
		{
			luaL_sandboxthread(State->Thread);
			TaskScheduler::SetThreadCapabilities(State->Thread, 8, MaxCapabilities);

			State->LoadStatus = luau_load(State->Thread, "@Script", State->Bytecode, State->BytecodeSize, NULL);
			if (State->LoadStatus != LUA_OK)
				return true;

			Closure* Chunk = clvalue(luaA_toobject(State->Thread, -1));
			if (Chunk)
				TaskScheduler::SetProtoCapabilities(Chunk->l.p, GetProtoCapabilitiesPtr());

			if (Shared::ClientTaskDeferRef != LUA_NOREF)
			{
				lua_rawgeti(State->Thread, LUA_REGISTRYINDEX, Shared::ClientTaskDeferRef);
			}
			else
			{
				lua_getglobal(State->Thread, "task");
				if (lua_type(State->Thread, -1) != LUA_TTABLE)
				{
					lua_pop(State->Thread, 1);
					if (Shared::RobloxState && Shared::RobloxState->gt)
						Shared::ClientGlobals = Shared::RobloxState->gt;
					PushRawGlobal(State->Thread, Shared::ClientGlobals, "task");
				}

				if (lua_type(State->Thread, -1) == LUA_TTABLE)
				{
					lua_getfield(State->Thread, -1, "defer");
					if (Shared::ClientTaskDeferRef == LUA_NOREF && lua_type(State->Thread, -1) == LUA_TFUNCTION)
					{
						Shared::ClientTaskRef = lua_ref(State->Thread, -2);
						Shared::ClientTaskDeferRef = lua_ref(State->Thread, -1);
					}
					lua_remove(State->Thread, -2);
				}
				else
				{
					lua_pop(State->Thread, 1);
					lua_pushnil(State->Thread);
				}
			}

			if (lua_type(State->Thread, -1) == LUA_TFUNCTION)
			{
				lua_insert(State->Thread, -2);
				State->CallStatus = lua_pcall(State->Thread, 1, 0, 0);
			}
			else
			{
				lua_pop(State->Thread, 1);
				State->CallStatus = lua_pcall(State->Thread, 0, 0, 0);
			}

			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			return false;
		}
	}
}

void Execution::ExecuteScript(lua_State* L, std::string Script)
{
	if (!L || Script.empty())
		return;

	int OriginalTop = lua_gettop(L);
	lua_State* ExecutionThread = lua_newthread(L);
	if (!ExecutionThread)
	{
		lua_settop(L, OriginalTop);
		return;
	}

	std::string Bytecode = Execution::CompileScript(Script);
	if (Bytecode.empty())
	{
		lua_settop(L, OriginalTop);
		return;
	}

	DispatchState State{};
	State.Thread = ExecutionThread;
	State.Bytecode = Bytecode.data();
	State.BytecodeSize = Bytecode.size();
	State.LoadStatus = LUA_ERRRUN;
	State.CallStatus = LUA_OK;

	RunDispatchGuard(&State);

	lua_settop(L, OriginalTop);
}
