/* Two macros that the LuaJIT of tolua adds to lauxlib.h. */
#ifndef BELFAST_NATIVE_COMPAT_H
#define BELFAST_NATIVE_COMPAT_H
#define lua_unref(L, ref) luaL_unref(L, LUA_REGISTRYINDEX, (ref))
#define lua_getref(L, ref) lua_rawgeti(L, LUA_REGISTRYINDEX, (ref))
/* a C bool takes one byte and C# reads four: the rest is whatever the register held */
#include <stdbool.h>
#undef bool
#define bool int
#ifdef GAME_BYTECODE
/* ours translates the bytecode of the game first: bytecode.c */
#define tolua_loadbuffer tolua_loadbuffer_standard
#endif
/* ours turns the JIT compiler off: extra.c */
#define tolua_openlibs tolua_openlibs_original
#endif
