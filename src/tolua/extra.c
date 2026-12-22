/* What the game asks of tolua and the public code does not have. */
#include "lua.h"
#include "lauxlib.h"
#include "luajit.h"

/* Without the JIT compiler, as on the phone: with its default limits, which are the ones the game leaves, a battle
   costs twice as much. For a test it is turned on from Lua: jit.on(). */
void tolua_openlibs_original(lua_State *L);
#undef tolua_openlibs
LUALIB_API void tolua_openlibs(lua_State *L)
{
    tolua_openlibs_original(L);
    luaJIT_setmode(L, 0, LUAJIT_MODE_ENGINE | LUAJIT_MODE_OFF);
}

/* In the game this is another name for luaL_loadbuffer: it loads the last block of scripts64 (it reports cheats to
   the official server), which comes in the bytecode of the game. With a server of your own it has no use: this
   leaves an empty function. */
static int empty_function(lua_State *L) { (void)L; return 0; }

LUALIB_API int tolua_clear(lua_State *L, const char *buff, int size, const char *name)
{
    (void)buff; (void)size; (void)name;
    lua_pushcfunction(L, empty_function);
    return 0;
}

/* The numbers of a vector: r = _G[Vector3.Get](v). With something that is not a vector that Get raises a Lua error,
   and tolua lets it jump over the C# code that asked; Mono on Windows is left with its stack badly linked and hangs
   at the next stack trace. Here it returns 0 with the message on top of the stack, and the C# side throws it as an
   exception. */
LUALIB_API int native_numbers(lua_State *L, int pos, int ref, int n, double *r)
{
    int i, ok;
    if (pos < 0 && pos > LUA_REGISTRYINDEX) pos += lua_gettop(L) + 1;
    lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
    lua_pushvalue(L, pos);
    ok = lua_pcall(L, 1, n, 0) == 0;
    if (!ok) return 0;
    for (i = 0; i < n; i++) r[i] = lua_tonumber(L, i - n);
    lua_pop(L, n);
    return 1;
}

/* luasocket: the game declares the function but never opens it (LuaScriptMgr.OpenLibs). */
LUALIB_API int luaopen_socket_core(lua_State *L) { lua_newtable(L); return 1; }
LUALIB_API int luaopen_mime_core(lua_State *L) { lua_newtable(L); return 1; }
