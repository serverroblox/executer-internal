#include <Roblox/Environment/Yielding/Yielding.hpp>

static void SehInvoke(const std::function<void()>& fn)
{
	__try
	{
		fn();
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
	}
}

void Yielding::RunYield()
{
	size_t ready = 0;
	{
		std::lock_guard<std::mutex> lock(Shared::YieldMutex);
		ready = Shared::YieldQueue.size();
	}

	while (ready-- > 0 && !Shared::lockedStep)
	{
		std::function<void()> YieldingRequest;
		{
			std::lock_guard<std::mutex> lock(Shared::YieldMutex);
			if (Shared::YieldQueue.empty())
				return;

			YieldingRequest = std::move(Shared::YieldQueue.front());
			Shared::YieldQueue.pop();
		}

		SehInvoke(YieldingRequest);
	}
}

int Yielding::YieldExecution(lua_State* L, const std::function<Yielded()>& YieldingClosure)
{
	lua_pushthread(L);
	int YieldedThreadRef = lua_ref(L, -1);
	lua_pop(L, 1);
	const uint64_t Epoch = Shared::StateGeneration.load();

	std::thread([=]
		{
			Yielded ResumeFunction = YieldingClosure();
			if (Epoch != Shared::StateGeneration.load() || Shared::lockedStep)
				return;

			std::lock_guard<std::mutex> lock(Shared::YieldMutex);
			if (Epoch != Shared::StateGeneration.load() || Shared::lockedStep)
				return;
			Shared::YieldQueue.emplace([=]() -> void
				{
					if (Epoch != Shared::StateGeneration.load() || !Shared::isInitializedOnGame || Shared::lockedStep)
						return;
					if (lua_status(L) != LUA_YIELD)
					{
						lua_unref(L, YieldedThreadRef);
						return;
					}

					int Results = 0;
					__try
					{
						Results = ResumeFunction(L);
					}
					__except (EXCEPTION_EXECUTE_HANDLER)
					{
						lua_pushstring(L, "yielding: resume callback raised a native exception");
						Results = 1;
					}

					lua_State* Carrier = lua_newthread(L);
					const int CarrierRef = lua_ref(L, -1);
					lua_pop(L, 1);

					lua_getglobal(Carrier, "task");
					lua_getfield(Carrier, -1, "defer");
					lua_remove(Carrier, -2);
					lua_pushthread(L);
					lua_xmove(L, Carrier, 1);
					lua_checkstack(Carrier, Results);
					lua_xmove(L, Carrier, Results);

					lua_pcall(Carrier, Results + 1, 0, 0);

					lua_unref(L, CarrierRef);
					lua_unref(L, YieldedThreadRef);
				});
		}).detach();

	return lua_yield(L, NULL);
}
