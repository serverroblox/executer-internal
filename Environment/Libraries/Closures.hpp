#pragma once
#include <string>
#include <cstdint>
#include <cstring>

#include <lstate.h>
#include <ldo.h>
#include <lfunc.h>
#include <lgc.h>
#include <lualib.h>
#include <unordered_map>
#include <unordered_set>
#include <lstate.h>
#include <lualib.h>
#include <string>
#include <cstdint>
#include <cstring>

#include <lstate.h>
#include <ldo.h>
#include <lfunc.h>
#include <lgc.h>
#include <lualib.h>
#include <unordered_map>
#include <unordered_set>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include <lstate.h>
#include <lualib.h>
#include <zstd.h>
#include <xxhash.h>

#include <Roblox/Shared/Shared.hpp>
#include <Roblox/Update/Offsets.hpp>
#include <Roblox/Hyperion/Execution/Execution.hpp>
#include <Roblox/Hyperion/TaskScheduler/TaskScheduler.hpp>
#include <Roblox/Environment/Environment.hpp>
#include <Windows.h>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <string>
#include <type_traits>
#include <cstring>

namespace Closures
{
#define lua_check(L, i) if (lua_gettop(L) > i) { lua_settop(L, i); }

    struct HookRecord
    {
        int OriginalRef = LUA_NOREF;
        int HookRef = LUA_NOREF;
    };

    struct NewCClosureRecord
    {
        int FunctionRef = LUA_NOREF;
        bool Reusable = false;
    };

    static constexpr const char* LuaHookDispatcherName = "__lunarium_hookfunction_dispatch";
    static const char HookRegistryKey = 0;
    static const char NccWrapperKey = 0;
    static const char NccCacheKey = 0;
    static std::unordered_map<global_State*, int> LuaHookDispatcherRefs;
    static std::unordered_map<global_State*, int> LuaHookDispatchClosureRefs;
    static std::string LuaHookDispatchBytecode;
    inline void ResetLibraryState()
    {
        LuaHookDispatcherRefs.clear();
        LuaHookDispatchClosureRefs.clear();
        LuaHookDispatchBytecode.clear();
    }

    static inline bool cl_isC(Closure* c) {
        return c->isC;
    }

    static inline uint8_t cl_nups(Closure* c) {
        return c->nupvalues;
    }

    static inline void gc_barrier(lua_State* L, global_State* g) {
        L->marked &= ~4u;
        L->gclist = g->gray;
        g->gray = obj2gco(L);
    }

    static inline Closure* to_closure(lua_State* L, int index)
    {
        luaL_checktype(L, index, LUA_TFUNCTION);
        return clvalue(index2addr(L, index));
    }

    static inline void push_closure(lua_State* L, Closure* closure)
    {
        luaC_threadbarrier(L);
        setclvalue(L, L->top, closure);
        incr_top(L);
    }

    static inline int finish_yieldable_call(lua_State* L)
    {
        if (L->status == SCHEDULED_REENTRY || L->status == LUA_YIELD || L->status == LUA_BREAK)
            return C_CALL_YIELD;

        return lua_gettop(L);
    }

    static int DispatchContinuation(lua_State* L, int status)
    {
        return lua_gettop(L);
    }

    static void push_weak_registry_table(lua_State* L, const void* key, const char* mode)
    {
        lua_rawcheckstack(L, 4);
        lua_pushlightuserdata(L, const_cast<void*>(key));
        lua_rawget(L, LUA_REGISTRYINDEX);
        if (lua_istable(L, -1))
            return;
        lua_pop(L, 1);

        lua_newtable(L);
        lua_newtable(L);
        lua_pushstring(L, mode);
        lua_setfield(L, -2, ("__mode"));
        lua_setmetatable(L, -2);

        lua_pushlightuserdata(L, const_cast<void*>(key));
        lua_pushvalue(L, -2);
        lua_rawset(L, LUA_REGISTRYINDEX);
    }

    static bool push_hook_entry(lua_State* L, Closure* target)
    {
        if (!target)
            return false;
        push_weak_registry_table(L, &HookRegistryKey, ("k"));
        push_closure(L, target);
        lua_rawget(L, -2);
        lua_remove(L, -2);
        if (lua_istable(L, -1))
            return true;
        lua_pop(L, 1);
        return false;
    }

    static void set_hook_entry(lua_State* L, Closure* target, int origIdx, int hookIdx, int rootIdx = 0)
    {
        origIdx = lua_absindex(L, origIdx);
        hookIdx = lua_absindex(L, hookIdx);
        if (rootIdx != 0)
            rootIdx = lua_absindex(L, rootIdx);
        push_weak_registry_table(L, &HookRegistryKey, ("k"));
        push_closure(L, target);
        lua_createtable(L, 3, 0);
        lua_pushvalue(L, origIdx);
        lua_rawseti(L, -2, 1);
        lua_pushvalue(L, hookIdx);
        lua_rawseti(L, -2, 2);
        lua_pushvalue(L, rootIdx != 0 ? rootIdx : origIdx);
        lua_rawseti(L, -2, 3);
        lua_rawset(L, -3);
        lua_pop(L, 1);
    }

    static void erase_hook_entry(lua_State* L, Closure* target)
    {
        if (!target)
            return;
        push_weak_registry_table(L, &HookRegistryKey, ("k"));
        push_closure(L, target);
        lua_pushnil(L);
        lua_rawset(L, -3);
        lua_pop(L, 1);
    }

    static bool push_ncc_wrapped(lua_State* L, Closure* wrapper)
    {
        if (!wrapper)
            return false;
        push_weak_registry_table(L, &NccWrapperKey, ("k"));
        push_closure(L, wrapper);
        lua_rawget(L, -2);
        lua_remove(L, -2);
        if (lua_isfunction(L, -1))
            return true;
        lua_pop(L, 1);
        return false;
    }

    static void set_ncc_wrapped(lua_State* L, Closure* wrapper, int innerIdx, bool reusable)
    {
        innerIdx = lua_absindex(L, innerIdx);
        push_weak_registry_table(L, &NccWrapperKey, ("k"));
        push_closure(L, wrapper);
        lua_pushvalue(L, innerIdx);
        lua_rawset(L, -3);
        lua_pop(L, 1);

        if (reusable)
        {
            push_weak_registry_table(L, &NccCacheKey, ("kv"));
            lua_pushvalue(L, innerIdx);
            push_closure(L, wrapper);
            lua_rawset(L, -3);
            lua_pop(L, 1);
        }
    }

    static void erase_ncc_wrapped(lua_State* L, Closure* wrapper)
    {
        if (!wrapper)
            return;
        push_weak_registry_table(L, &NccWrapperKey, ("k"));
        push_closure(L, wrapper);
        lua_pushnil(L);
        lua_rawset(L, -3);
        lua_pop(L, 1);
    }

    static inline int call_top_function(lua_State* L)
    {
        if (!lua_isfunction(L, -1))
        {
            lua_pop(L, 1);
            luaL_error(L, ("hookfunction: referenced value is not a function"));
        }

        lua_rawcheckstack(L, 2);
        lua_insert(L, 1);
        luaD_call(L, L->base, LUA_MULTRET);
        return finish_yieldable_call(L);
    }

    static Closure* clone_closure(lua_State* L, Closure* source)
    {
        Closure* clone = nullptr;

        if (source->isC)
        {
            clone = luaF_newCclosure(L, source->nupvalues, source->env);
            clone->stacksize = source->stacksize;
            clone->preload = source->preload;
            clone->c.f = source->c.f;
            clone->c.cont = static_cast<lua_Continuation>(source->c.cont);
            clone->c.debugname = source->c.debugname;

            for (int i = 0; i < source->nupvalues; ++i)
            {
                setobj2n(L, &clone->c.upvals[i], &source->c.upvals[i]);
                luaC_barrier(L, clone, &clone->c.upvals[i]);
            }

            if (push_ncc_wrapped(L, source))
            {
                set_ncc_wrapped(L, clone, -1, false);
                lua_pop(L, 1);
            }
        }
        else
        {
            clone = luaF_newLclosure(L, source->nupvalues, source->env, source->l.p);
            clone->stacksize = source->stacksize;
            clone->preload = source->preload;

            for (int i = 0; i < source->nupvalues; ++i)
            {
                setobj2n(L, &clone->l.uprefs[i], &source->l.uprefs[i]);
                luaC_barrier(L, clone, &clone->l.uprefs[i]);
            }
        }

        return clone;
    }

    static inline void push_clone(lua_State* L, Closure* source)
    {
        push_closure(L, clone_closure(L, source));
    }

    static void copy_closure_body(lua_State* L, Closure* target, Closure* source)
    {
        target->stacksize = source->stacksize;
        target->preload = source->preload;
        target->nupvalues = source->nupvalues;
        target->env = source->env;
        if (source->env)
            luaC_objbarrier(L, target, source->env);

        if (source->isC)
        {
            target->c.f = source->c.f;
            target->c.cont = static_cast<lua_Continuation>(source->c.cont);
            target->c.debugname = source->c.debugname;

            for (int i = 0; i < source->nupvalues; ++i)
            {
                setobj2n(L, &target->c.upvals[i], &source->c.upvals[i]);
                luaC_barrier(L, target, &target->c.upvals[i]);
            }
        }
        else
        {
            target->l.p = source->l.p;
            if (source->l.p)
                luaC_objbarrier(L, target, source->l.p);

            for (int i = 0; i < source->nupvalues; ++i)
            {
                setobj2n(L, &target->l.uprefs[i], &source->l.uprefs[i]);
                luaC_barrier(L, target, &target->l.uprefs[i]);
            }
        }
    }

    static int NewCClosureDispatcher(lua_State* L)
    {
        Closure* current = curr_func(L);
        if (!push_ncc_wrapped(L, current))
            luaL_error(L, ("newcclosure: missing wrapped function"));

        return call_top_function(L);
    }

    static int HookCDispatcher(lua_State* L)
    {
        Closure* current = curr_func(L);
        if (!push_hook_entry(L, current))
            luaL_error(L, ("hookfunction: missing hook"));

        const int entryIdx = lua_gettop(L);
        bool useOriginal = false;
        if (current == Environment::IndexClosurePtr &&
            (lua_gettop(L) - 1 < 2 || lua_type(L, 1) != LUA_TUSERDATA || lua_type(L, 2) != LUA_TSTRING))
        {
            useOriginal = true;
        }
        else if (current == Environment::NewindexClosurePtr &&
            (lua_gettop(L) - 1 < 3 || lua_type(L, 1) != LUA_TUSERDATA || lua_type(L, 2) != LUA_TSTRING))
        {
            useOriginal = true;
        }
        else if (current == Environment::NamecallClosurePtr &&
            (!L->namecall || !L->namecall->data || lua_gettop(L) - 1 < 1 || lua_type(L, 1) != LUA_TUSERDATA))
        {
            useOriginal = true;
        }

        if (useOriginal)
        {
            lua_rawgeti(L, entryIdx, 3);
            if (!lua_isfunction(L, -1))
            {
                lua_pop(L, 1);
                lua_rawgeti(L, entryIdx, 1);
            }
            if (!lua_isfunction(L, -1))
            {
                lua_pop(L, 1);
                lua_rawgeti(L, entryIdx, 2);
            }
        }
        else
        {
            lua_rawgeti(L, entryIdx, 2);
        }
        lua_remove(L, entryIdx);
        return call_top_function(L);
    }

    static int HookLuaDispatcher(lua_State* L)
    {
        Closure* target = nullptr;
        if (L->ci > L->base_ci)
        {
            CallInfo* caller = L->ci - 1;
            if (caller->func && ttisfunction(caller->func))
                target = clvalue(caller->func);
        }

        if (!target && lua_gettop(L) >= 1 && lua_isfunction(L, 1))
        {
            target = to_closure(L, 1);
            lua_remove(L, 1);
        }

        if (!push_hook_entry(L, target))
            luaL_error(L, ("hookfunction: missing Lua hook"));

        const int entryIdx = lua_gettop(L);
        lua_rawgeti(L, entryIdx, 2);
        lua_remove(L, entryIdx);
        return call_top_function(L);
    }

    static Proto* ensure_lua_hook_dispatcher_proto(lua_State* L, Proto* templateProto)
    {
        int& closureRef = LuaHookDispatchClosureRefs[L->global];
        if (closureRef == 0 || closureRef == LUA_NOREF)
        {
            closureRef = LUA_NOREF;
            lua_pushcclosurek(L, HookLuaDispatcher, nullptr, 0, DispatchContinuation);
            Closure* dcl = clvalue(index2addr(L, -1));
            if (dcl && L->global && L->global->mainthread && L->global->mainthread->gt)
            {
                dcl->env = L->global->mainthread->gt;
                luaC_objbarrier(L, dcl, dcl->env);
            }
            closureRef = lua_ref(L, -1);
            lua_pop(L, 1);
        }

        lua_getref(L, closureRef);
        Closure* dispatchCl = clvalue(index2addr(L, -1));
        lua_pop(L, 1);

        if (LuaHookDispatchBytecode.empty())
            LuaHookDispatchBytecode = Execution::CompileScript(("local _ = \"__ZELAX_HOOK__\"; return _(...)"));

        if (!LuaHookDispatchBytecode.empty() &&
            luau_load(L, ("=?"), LuaHookDispatchBytecode.data(), LuaHookDispatchBytecode.size(), NULL) == LUA_OK)
        {
            Closure* closure = clvalue(index2addr(L, -1));
            Proto* proto = closure ? closure->l.p : nullptr;
            bool patchedSlot = false;
            if (proto && proto->k)
            {
                for (int i = 0; i < proto->sizek; ++i)
                {
                    if (proto->k[i].tt == LUA_TSTRING)
                    {
                        TString* ts = tsvalue(&proto->k[i]);
                        if (ts && strcmp(getstr(ts), ("__ZELAX_HOOK__")) == 0)
                        {
                            setclvalue(L, &proto->k[i], dispatchCl);
                            luaC_objbarrier(L, proto, dispatchCl);
                            patchedSlot = true;
                            break;
                        }
                    }
                }
            }

            if (patchedSlot && proto)
            {
                if (templateProto)
                {
                    if (TString* src = templateProto->source.Get())
                    {
                        proto->source.Set(src);
                        luaC_objbarrier(L, proto, src);
                    }
                    if (TString* dbg = templateProto->debugname.Get())
                    {
                        proto->debugname.Set(dbg);
                        luaC_objbarrier(L, proto, dbg);
                    }
                    proto->linedefined = templateProto->linedefined;
                }
                TaskScheduler::SetProtoCapabilities(proto, &MaxCapabilities);
                return proto;
            }

            lua_pop(L, 1);
        }

        int& fallbackRef = LuaHookDispatcherRefs[L->global];
        if (fallbackRef != 0 && fallbackRef != LUA_NOREF)
        {
            lua_getref(L, fallbackRef);
            Closure* closure = clvalue(index2addr(L, -1));
            Proto* proto = closure->l.p;
            return proto;
        }

        std::string bytecode = Execution::CompileScript(("local f = debug.info(1, \"f\"); return __lunarium_hookfunction_dispatch(f, ...)"));
        if (luau_load(L, ("=?"), bytecode.data(), bytecode.size(), NULL) != LUA_OK)
        {
            lua_error(L);
        }

        Closure* closure = clvalue(index2addr(L, -1));
        TaskScheduler::SetProtoCapabilities(closure->l.p, &MaxCapabilities);
        fallbackRef = lua_ref(L, -1);
        Proto* proto = closure->l.p;
        return proto;
    }

    static int clonefunction(lua_State* L)
    {
        Closure* source = to_closure(L, 1);
        push_clone(L, source);
        return 1;
    }

    static int hookfunction(lua_State* L)
    {
        Closure* target = to_closure(L, 1);
        Closure* hook = to_closure(L, 2);

        int rootIdx = 0;

        if (push_hook_entry(L, target))
        {
            const int entryIdx = lua_gettop(L);
            lua_rawgeti(L, entryIdx, 3);
            if (!lua_isfunction(L, -1))
            {
                lua_pop(L, 1);
                lua_rawgeti(L, entryIdx, 1);
            }
            Closure* rootOriginal = to_closure(L, -1);

            if (hook == rootOriginal)
            {
                lua_remove(L, entryIdx);
                if (target->isC != rootOriginal->isC)
                {
                    if (target->isC && !rootOriginal->isC && push_ncc_wrapped(L, target))
                    {
                        lua_pop(L, 1);
                        target->stacksize = LUA_MINSTACK;
                        target->preload = 0;
                        target->nupvalues = 0;
                        target->env = rootOriginal->env;
                        target->c.f = NewCClosureDispatcher;
                        target->c.cont = DispatchContinuation;
                        target->c.debugname = rootOriginal->c.debugname;
                        if (rootOriginal->env)
                            luaC_objbarrier(L, target, rootOriginal->env);
                    }
                    else
                    {
                        lua_pop(L, 1);
                        luaL_error(L, ("hookfunction: incompatible closure layout"));
                    }
                }
                else
                {
                    copy_closure_body(L, target, rootOriginal);

                    if (target->isC)
                    {
                        if (push_ncc_wrapped(L, rootOriginal))
                        {
                            set_ncc_wrapped(L, target, -1, true);
                            lua_pop(L, 1);
                        }
                        else if (push_ncc_wrapped(L, target))
                        {
                            lua_pop(L, 1);
                            erase_ncc_wrapped(L, target);
                        }
                    }
                }

                erase_hook_entry(L, target);
                return 1;
            }

            // Preserve root original on stack at rootIdx, push previous hook as returned original.
            rootIdx = lua_gettop(L);
            lua_rawgeti(L, entryIdx, 2);
            if (!lua_isfunction(L, -1))
            {
                lua_pop(L, 1);
                lua_pushvalue(L, rootIdx);
            }
            lua_remove(L, entryIdx);
        }
        else
        {
            if (target->isC && push_ncc_wrapped(L, target))
            {
                // Original of a NewCClosure is the underlying Lua closure on stack
            }
            else
            {
                push_clone(L, target);
            }
        }

        const int origIdx = lua_gettop(L);
        set_hook_entry(L, target, origIdx, 2, rootIdx);

        if (target->isC)
        {
            target->c.f = HookCDispatcher;
            target->c.cont = DispatchContinuation;
        }
        else if (!hook->isC && hook->nupvalues <= target->nupvalues)
        {
            LuaTable* savedEnv = target->env;
            copy_closure_body(L, target, hook);
            target->env = savedEnv;
            if (savedEnv)
                luaC_objbarrier(L, target, savedEnv);
        }
        else
        {
            Proto* origProto = target->l.p;
            Proto* dispatcher = ensure_lua_hook_dispatcher_proto(L, origProto);

            target->stacksize = dispatcher->maxstacksize;
            target->preload = 0;
            target->nupvalues = 0;
            target->l.p = dispatcher;
            luaC_objbarrier(L, target, dispatcher);
            lua_pop(L, 1); // pop closure kept alive during dispatcher attachment
        }

        lua_pushvalue(L, origIdx);
        if (rootIdx != 0)
            lua_remove(L, rootIdx);
        lua_remove(L, lua_absindex(L, origIdx > rootIdx && rootIdx != 0 ? origIdx - 1 : origIdx));
        return 1;
    }

    static int restorefunction(lua_State* L)
    {
        Closure* target = to_closure(L, 1);
        if (!push_hook_entry(L, target))
        {
            lua_pushboolean(L, false);
            return 1;
        }

        const int entryIdx = lua_gettop(L);
        lua_rawgeti(L, entryIdx, 3);
        if (!lua_isfunction(L, -1))
        {
            lua_pop(L, 1);
            lua_rawgeti(L, entryIdx, 1);
        }
        if (!lua_isfunction(L, -1))
        {
            lua_pop(L, 2);
            erase_hook_entry(L, target);
            lua_pushboolean(L, false);
            return 1;
        }

        Closure* original = to_closure(L, -1);

        if (target->isC != original->isC)
        {
            if (target->isC && !original->isC && push_ncc_wrapped(L, target))
            {
                lua_pop(L, 1);
                target->stacksize = LUA_MINSTACK;
                target->preload = 0;
                target->nupvalues = 0;
                target->env = original->env;
                target->c.f = NewCClosureDispatcher;
                target->c.cont = DispatchContinuation;
                target->c.debugname = original->c.debugname;
                if (original->env)
                    luaC_objbarrier(L, target, original->env);

                lua_pop(L, 2);
                erase_hook_entry(L, target);

                lua_pushboolean(L, true);
                return 1;
            }

            lua_pop(L, 2);
            luaL_error(L, ("restorefunction: incompatible closure layout"));
        }

        copy_closure_body(L, target, original);
        if (target->isC)
        {
            if (push_ncc_wrapped(L, original))
            {
                set_ncc_wrapped(L, target, -1, true);
                lua_pop(L, 1);
            }
            else if (push_ncc_wrapped(L, target))
            {
                lua_pop(L, 1);
                erase_ncc_wrapped(L, target);
            }
        }
        lua_pop(L, 2);

        erase_hook_entry(L, target);

        lua_pushboolean(L, true);
        return 1;
    }

    int newcclosure(lua_State* L)
    {
        luaL_checktype(L, 1, LUA_TFUNCTION);
        Closure* closure = clvalue(index2addr(L, 1));
        if (closure->isC) {
            lua_pushvalue(L, 1);
            return 1;
        }

        push_weak_registry_table(L, &NccCacheKey, ("kv"));
        lua_pushvalue(L, 1);
        lua_rawget(L, -2);
        if (lua_isfunction(L, -1))
        {
            lua_remove(L, -2);
            return 1;
        }
        lua_pop(L, 2);

        const char* debugname = lua_isstring(L, 2) ? lua_tostring(L, 2) : nullptr;
        lua_pushcclosurek(L, NewCClosureDispatcher, debugname, 0, DispatchContinuation);
        Closure* wrapper = clvalue(index2addr(L, -1));

        wrapper->env = closure->env;
        if (closure->env)
            luaC_objbarrier(L, wrapper, closure->env);

        set_ncc_wrapped(L, wrapper, 1, true);
        return 1;
    }

    int isnewcclosure(lua_State* L)
    {
        luaL_checktype(L, 1, LUA_TFUNCTION);
        Closure* closure = clvalue(index2addr(L, 1));
        if (closure->isC && closure->c.f == NewCClosureDispatcher)
        {
            lua_pushboolean(L, true);
            return 1;
        }
        bool isWrapped = push_ncc_wrapped(L, closure);
        if (isWrapped)
            lua_pop(L, 1);
        lua_pushboolean(L, isWrapped);
        return 1;
    }

    int loadstring(lua_State* L)
    {
        luaL_checktype(L, 1, LUA_TSTRING);

        const char* ChunkName = luaL_optstring(L, 2, ("Zelax"));

        std::string Bytecode = Execution::CompileScript(lua_tostring(L, 1));

        if (luau_load(L, ChunkName, Bytecode.data(), Bytecode.size(), NULL) != LUA_OK)
        {
            lua_pushnil(L);
            lua_insert(L, -2);
            return 2;
        }

        Closure* cls = clvalue(luaA_toobject(L, -1));
        TaskScheduler::SetProtoCapabilities(cls->l.p, &MaxCapabilities);

        lua_setsafeenv(L, LUA_ENVIRONINDEX, false);

        return 1;
    }

    int iscclosure(lua_State* L)
    {
        if (!lua_isfunction(L, 1))
        {
            lua_pushboolean(L, false);
            return 1;
        }
        lua_pushboolean(L, lua_iscfunction(L, 1));
        return 1;
    }

    int islclosure(lua_State* L)
    {
        if (!lua_isfunction(L, 1))
        {
            lua_pushboolean(L, false);
            return 1;
        }
        lua_pushboolean(L, !lua_iscfunction(L, 1));
        return 1;
    }

    inline bool IsExecutorProto(Proto* proto)
    {
        if (!proto)
            return false;

        if (proto->userdata)
        {
            void* raw = proto->userdata.Get();
            if (raw && *static_cast<uintptr_t*>(raw) == MaxCapabilities)
                return true;
        }

        for (int i = 0; proto->p && i < proto->sizep; ++i)
        {
            if (IsExecutorProto(proto->p[i]))
                return true;
        }

        return false;
    }

    inline bool IsExecutorClosure(Closure* closure, lua_State* L = nullptr)
    {
        if (!closure)
            return false;

        if (L && push_hook_entry(L, closure))
        {
            const int entryIdx = lua_gettop(L);
            lua_rawgeti(L, entryIdx, 1);
            Closure* orig = lua_isfunction(L, -1) ? clvalue(index2addr(L, -1)) : nullptr;
            lua_pop(L, 2);
            if (orig && orig != closure)
                return IsExecutorClosure(orig, L);
        }

        if (Shared::ExecutorClosures.contains(closure))
            return true;

        if (L && push_ncc_wrapped(L, closure))
        {
            lua_pop(L, 1);
            return true;
        }

        if (!closure->isC)
            return IsExecutorProto(closure->l.p);

        if (closure->c.f == NewCClosureDispatcher)
            return true;

        if (closure->c.f == HookCDispatcher || closure->c.f == HookLuaDispatcher)
            return false;

        for (Closure* registered : Environment::function_array)
        {
            if (!registered)
                continue;

            if (registered == closure)
                return true;

            if (registered->isC && registered->c.f == closure->c.f)
                return true;
        }

        return false;
    }

    auto is_executor_closure(lua_State* rl) -> int
    {
        if (lua_type(rl, 1) != LUA_TFUNCTION) {
            lua_pushboolean(rl, false);
            return 1;
        }

        Closure* closure = clvalue(index2addr(rl, 1));
        lua_pushboolean(rl, IsExecutorClosure(closure, rl));
        return 1;
    }

    inline int cloneref(lua_State* L) {
        lua_check(L, 1);
        luaL_checktype(L, 1, LUA_TUSERDATA);
        std::string ud_t = luaL_typename(L, 1);
        if (ud_t != ("Instance"))
            luaL_typeerrorL(L, 1, ("Instance"));
        const auto instance = *static_cast<void**>(lua_touserdata(L, 1));
        lua_pushlightuserdata(L, Hyperion::PushInstance);
        lua_rawget(L, LUA_REGISTRYINDEX);
        lua_pushlightuserdata(L, instance);
        lua_rawget(L, -2);
        lua_pushlightuserdata(L, instance);
        lua_pushnil(L);
        lua_rawset(L, -4);
        Hyperion::PushInstance(L, lua_touserdata(L, 1));
        lua_pushlightuserdata(L, instance);
        lua_pushvalue(L, -3);
        lua_rawset(L, -5);
        return 1;
    }

    inline int gettenv(lua_State* L)
    {
        luaL_checktype(L, 1, LUA_TTHREAD);
        lua_State* thread = lua_tothread(L, 1);
        if (!thread || !thread->gt || (thread->global && L->global && thread->global != L->global)) {
            lua_pushnil(L);
            return 1;
        }
        lua_rawcheckstack(L, 1);
        luaC_threadbarrier(L);
        sethvalue(L, L->top, thread->gt);
        incr_top(L);
        return 1;
    }
    static int isfunctionhooked(lua_State* L)
    {
        luaL_checktype(L, 1, LUA_TFUNCTION);
        Closure* closure = clvalue(index2addr(L, 1));
        bool hooked = push_hook_entry(L, closure);
        if (hooked)
            lua_pop(L, 1);
        lua_pushboolean(L, hooked);
        return 1;
    }

    int compareclosures(lua_State* L)
    {
        luaL_checktype(L, 1, LUA_TFUNCTION);
        luaL_checktype(L, 2, LUA_TFUNCTION);

        Closure* a = clvalue(index2addr(L, 1));
        Closure* b = clvalue(index2addr(L, 2));

        if (!a || !b) {
            lua_pushboolean(L, false);
            return 1;
        }

        bool same = false;
        if (a->isC && b->isC) {
            same = (a->c.f == b->c.f);
        }
        else if (!a->isC && !b->isC) {
            same = (a->l.p == b->l.p);
        }

        lua_pushboolean(L, same);
        return 1;
    }
    int checkcaller(lua_State* L) {
        if (Shared::VoltState && L == Shared::VoltState) {
            lua_pushboolean(L, true);
            return 1;
        }
        if (L && L->userdata && L->userdata->capabilities == MaxCapabilities) {
            lua_pushboolean(L, true);
            return 1;
        }
        lua_pushboolean(L, false);
        return 1;
    }
    void RegisterLibrary(lua_State* L)
    {
        Utils::AddFunction(L, ("loadstring"), Closures::loadstring);
        Utils::AddFunction(L, ("hookfunction"), Closures::hookfunction);
        Utils::AddFunction(L, ("hookfunc"), Closures::hookfunction);
        Utils::AddFunction(L, ("replaceclosure"), Closures::hookfunction);
        Utils::AddFunction(L, ("newcclosure"), Closures::newcclosure);
        Utils::AddFunction(L, ("isnewcclosure"), Closures::isnewcclosure);
        Utils::AddFunction(L, ("restorefunction"), Closures::restorefunction);
        Utils::AddFunction(L, ("restorefunc"), Closures::restorefunction);
        Utils::AddFunction(L, ("clonefunction"), Closures::clonefunction);
        Utils::AddFunction(L, ("iscclosure"), Closures::iscclosure);
        Utils::AddFunction(L, ("islclosure"), Closures::islclosure);
        Utils::AddFunction(L, ("checkcaller"), Closures::checkcaller);

        Utils::AddFunction(L, ("isourclosure"), Closures::is_executor_closure);
        Utils::AddFunction(L, ("checkclosure"), Closures::is_executor_closure);
        Utils::AddFunction(L, ("isexecutorclosure"), Closures::is_executor_closure);
        Utils::AddFunction(L, ("isexecutorfunction"), Closures::is_executor_closure);
        Utils::AddFunction(L, ("cloneref"), Closures::cloneref);
        Utils::AddFunction(L, ("gettenv"), gettenv);
        Utils::AddFunction(L, ("isfunctionhooked"), isfunctionhooked);
        Utils::AddFunction(L, ("compareclosures"), compareclosures);
    }
}
