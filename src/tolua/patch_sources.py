r"""What is fixed in third-party code before building tolua.dll: copies of tolua.c and lj_err.c (with the ljamalg.c that
includes it) go to <target>. If a new version changes the text, it fails and says which one.
  python -I patch_sources.py <tolua_runtime> <luajit/src> <target>
"""
import sys
from pathlib import Path

TOLUA = [  # text, replacement
    # error() without a message crashed the program
    ('if (NULL != strstr(msg, "stack traceback:"))', 'if (msg && strstr(msg, "stack traceback:"))'),
    # four are used (& 3) and there were three: the fourth one wrote over the memory next to it
    ("static luaL_Buffer lua_buffer[3];", "static luaL_Buffer lua_buffer[4];"),
    # it read one character before the start of the name
    ("while(len-- >= 0)", "while(--len >= 0)"),
    # in a function registered without a wrapper (lua_pushcfunction) that variable does not exist, and the nil of the whole machine was written
    ("    lua_pushboolean(L, 1);\n    lua_replace(L, lua_upvalueindex(1));\n",
     "    if (lua_type(L, lua_upvalueindex(1)) == LUA_TBOOLEAN) { lua_pushboolean(L, 1); lua_replace(L, lua_upvalueindex(1)); }\n"),
]
LJ_ERR = [
    # an error that nobody catches: on Windows the exception closes the program; on the phone it reaches the C# handler (ToLua.Panic)
    ("#if LJ_UNWIND_EXT\n  err_raise_ext(errcode);\n",
     "#if LJ_UNWIND_EXT\n  if (err_unwind(L, NULL, 0) == (void *)L) for (;;) err_unwind(L, NULL, errcode);  /* one frame at a time; the last one calls panic */\n  err_raise_ext(errcode);\n"),
]


def copy(source, target, changes):
    t = source.read_text(encoding="utf-8-sig").replace("\r\n", "\n")
    for old, new in changes:
        if t.count(old) != 1:
            raise SystemExit(f"{source}: this text should be there once and is there {t.count(old)} times:\n{old}")
        t = t.replace(old, new)
    target.write_text(t, encoding="utf-8", newline="\n")


tolua, luajit, target = map(Path, sys.argv[1:4])
target.mkdir(parents=True, exist_ok=True)
copy(tolua / "tolua.c", target / "tolua.c", TOLUA)
copy(luajit / "lj_err.c", target / "lj_err.c", LJ_ERR)
copy(luajit / "ljamalg.c", target / "ljamalg.c", [])
