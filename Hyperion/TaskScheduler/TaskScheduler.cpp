#include "TaskScheduler.hpp"

#include <Roblox/Shared/Memory.hpp>

static inline bool CheckMemory(uintptr_t address)
{
	if (address < 0x10000 || address > 0x7FFFFFFFFFFF)
		return false;

	MEMORY_BASIC_INFORMATION mbi;
	if (VirtualQuery(reinterpret_cast<void*>(address), &mbi, sizeof(mbi)) == 0)
		return false;

	if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD) || mbi.State != MEM_COMMIT)
		return false;

	return true;
}

uintptr_t TaskScheduler::GetDatamodel()
{
	if (!Memory::CanRead(Offsets::DataModel::FakeDataModelPointer, sizeof(uintptr_t)))
		return 0;

	const uintptr_t cotch1 = *reinterpret_cast<uintptr_t*>(Offsets::DataModel::FakeDataModelPointer);
	if (!cotch1 || !Memory::CanRead(cotch1 + Offsets::DataModel::FakeDataModelToDataModel, sizeof(uintptr_t)))
		return 0;

	return *reinterpret_cast<uintptr_t*>(cotch1 + Offsets::DataModel::FakeDataModelToDataModel);
}

static uintptr_t ReadScriptContextFromJob(uintptr_t Job, uintptr_t DataModel)
{
	__try
	{
		const uintptr_t Context = *reinterpret_cast<uintptr_t*>(Job + Offsets::TaskScheduler::JobScriptContext);
		if (!Context || !CheckMemory(Context + Offsets::ScriptContext::DataModel))
			return 0;

		const uintptr_t ContextDataModel = *reinterpret_cast<uintptr_t*>(Context + Offsets::ScriptContext::DataModel);
		if (ContextDataModel != DataModel && ContextDataModel + Offsets::DataModel::InstanceSubobject != DataModel)
			return 0;

		return Context;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return 0;
	}
}

uintptr_t TaskScheduler::GetScriptContext(uintptr_t DataModel)
{
	if (!DataModel || !Utils::CheckMemory(DataModel))
		return 0;

	const uintptr_t Job = TaskScheduler::GetJobByTypeName("WaitingHybridScriptsJob", DataModel);
	if (!Job)
		return 0;

	return ReadScriptContextFromJob(Job, DataModel);
}

lua_State* TaskScheduler::GetLuaStateForInstance(uintptr_t sc)
{
	if (!sc)
		return nullptr;

	__try
	{
		*reinterpret_cast<BOOLEAN*>(sc + Offsets::ScriptContext::RequireBypass) = TRUE;
		uintptr_t identity = 2;
		uintptr_t script = 0;
		lua_State* state = Hyperion::GetLuaStateForInstance(sc, &identity, &script);
		if (!state || !CheckMemory(reinterpret_cast<uintptr_t>(state)) || state->tt != LUA_TTHREAD || !state->global)
			return nullptr;
		return state;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return nullptr;
	}
}

lua_State* TaskScheduler::GetLuaState(uintptr_t ScriptContext, uintptr_t Identity, uintptr_t Script)
{
	if (!ScriptContext || !Utils::CheckMemory(ScriptContext))
		return nullptr;

	__try
	{
		return Hyperion::GetLuaStateForInstance(ScriptContext, &Identity, &Script);
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return nullptr;
	}
}

int TaskScheduler::GetGameLoaded(uintptr_t Datamodel)
{
	if (!Datamodel || !Utils::CheckMemory(Datamodel + Offsets::DataModel::PlaceId))
		return 0;

	__try
	{
		return *reinterpret_cast<int64_t*>(Datamodel + Offsets::DataModel::PlaceId) > 0 ? 1 : 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return 0;
	}
}

uintptr_t TaskScheduler::GetJobByName(const std::string& Name)
{
	return GetJobByTypeName(Name, 0);
}

uintptr_t TaskScheduler::GetJobByTypeName(const std::string& TypeName, uintptr_t DataModel)
{
	__try
	{
		uintptr_t Scheduler = *reinterpret_cast<uintptr_t*>(Offsets::TaskScheduler::TaskSchedulerPtr);
		if (!Scheduler || !Utils::CheckMemory(Scheduler + 0x200))
			return 0;

		uintptr_t JobsStart = *reinterpret_cast<uintptr_t*>(Scheduler + Offsets::TaskScheduler::JobStart);
		uintptr_t JobsEnd = *reinterpret_cast<uintptr_t*>(Scheduler + Offsets::TaskScheduler::JobEnd);
		if (!JobsStart || !JobsEnd || JobsStart >= JobsEnd ||
			(JobsEnd - JobsStart) % 0x10 != 0 || (JobsEnd - JobsStart) / 0x10 > 65536)
			return 0;

		const size_t nameLen = TypeName.size();
		if (nameLen == 0 || nameLen >= 0x100)
			return 0;

		for (uintptr_t Current = JobsStart; Current < JobsEnd; Current += 0x10)
		{
			uintptr_t Job = *reinterpret_cast<uintptr_t*>(Current);
			if (!Job || Job < 0x10000 || Job > 0x7FFFFFFFFFFF)
				continue;

			const uintptr_t nameAddress = Job + Offsets::TaskScheduler::JobName;
			const size_t size = *reinterpret_cast<const size_t*>(nameAddress + 0x10);
			const size_t capacity = *reinterpret_cast<const size_t*>(nameAddress + 0x18);
			if (size != nameLen || capacity < size || capacity > 0x10000)
				continue;

			const char* candidate = capacity < 16
				? reinterpret_cast<const char*>(nameAddress)
				: *reinterpret_cast<const char* const*>(nameAddress);
			if (!candidate || reinterpret_cast<uintptr_t>(candidate) < 0x10000 ||
				reinterpret_cast<uintptr_t>(candidate) > 0x7FFFFFFFFFFF)
				continue;

			if (memcmp(candidate, TypeName.c_str(), nameLen) != 0)
				continue;

			if (DataModel)
			{
				const uintptr_t Context = *reinterpret_cast<uintptr_t*>(Job + Offsets::TaskScheduler::JobScriptContext);
				if (!Context || Context < 0x10000 || Context > 0x7FFFFFFFFFFF)
					continue;
				const uintptr_t Owner = *reinterpret_cast<uintptr_t*>(Context + Offsets::ScriptContext::DataModel);
				if (Owner != DataModel && Owner + Offsets::DataModel::InstanceSubobject != DataModel)
					continue;
			}

			return Job;
		}

		return 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return 0;
	}
}

void TaskScheduler::SetProtoCapabilities(Proto* Root, uintptr_t* Capabilities)
{
	if (!Root)
		return;

	std::vector<Proto*> Pending{ Root };
	while (!Pending.empty())
	{
		Proto* Current = Pending.back();
		Pending.pop_back();
		if (!Current)
			continue;

		Current->userdata = Capabilities;
		if (Current->sizep < 0 || Current->sizep > 100000 || (!Current->p && Current->sizep != 0))
			continue;

		for (int Index = 0; Index < Current->sizep; ++Index)
			if (Current->p[Index])
				Pending.push_back(Current->p[Index]);
	}
}

void TaskScheduler::SetThreadCapabilities(lua_State* L, int Level, uintptr_t Capabilities)
{
	if (!L || !L->userdata)
		return;

	L->userdata->identity.type = Level;
	L->userdata->capabilities = Capabilities;
}

void TaskScheduler::SetIdentity(lua_State* Thread, int Identity, bool IsInstance)
{
	if (!Thread || !Thread->userdata)
		return;

	RobloxExtraSpace* basedData = reinterpret_cast<RobloxExtraSpace*>(Thread->userdata);
	basedData->identity.type = Identity;
	basedData->capabilities = Hyperion::GetCapabilities(&Identity);

	if (IsInstance)
	{
		uintptr_t IdentityPointer = *reinterpret_cast<uintptr_t*>(Offsets::Identity::Identity);
		if (!IdentityPointer || IdentityPointer > 0xFFFFFFFFFFFF)
			return;

		uintptr_t IdentityStructure = Hyperion::GetIdentityStruct(IdentityPointer);
		if (!IdentityStructure)
			return;

		*reinterpret_cast<int32_t*>(IdentityStructure) = Identity;
		*reinterpret_cast<uintptr_t*>(IdentityStructure + Offsets::Capabilities::Capabilities) = Hyperion::GetCapabilities(&Identity);
	}
}

void TaskScheduler::RequestExecution(std::string Script)
{
	std::lock_guard<std::mutex> lock(Shared::ExecutionRequestsMutex);
	Shared::ExecutionRequests.push_back(Script);
}

void TaskScheduler::SendScript(const std::string& Script)
{
	std::lock_guard<std::mutex> lock(Shared::ExecutionRequestsMutex);
	Shared::ExecutionRequests.push_back(Script);
}
