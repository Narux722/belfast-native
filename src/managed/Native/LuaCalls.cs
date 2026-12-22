using System;
using System.Runtime.InteropServices;
using System.Text;
using LuaInterface;

namespace Native
{
    /// <summary>
    /// A vector passed wrong ("t.localPosition = nil") raises a Lua error inside tolua.dll. On a phone that error
    /// jumps over the C# that asked for it; Windows' Mono hangs at the next stack trace after such a jump. Here it
    /// comes back as a C# exception, and tolua's wrapper turns it into the same Lua error.
    /// </summary>
    public static unsafe class Vectors
    {
        [DllImport("tolua", CallingConvention = CallingConvention.Cdecl)]
        static extern int native_numbers(IntPtr L, int pos, int which, int n, double* r);

        const int VEC3 = 8, VEC2 = 10, VEC4 = 12, QUATERNION = 14, COLOR = 16, LAYERS = 18;   // LUA_RIDX_UNPACK* in tolua.h

        static void Read(IntPtr L, int pos, int which, int n, double* r)
        {
            if (native_numbers(L, pos, which, n, r) != 0) return;
            string e = LuaDLL.lua_tostring(L, -1); LuaDLL.lua_pop(L, 1);
            throw new LuaException(e);
        }

        [Patch("azurlane.tolua.main", "LuaInterface.LuaDLL", "tolua_getvec2", 4)]
        public static void GetVec2(IntPtr L, int pos, out float x, out float y) { double* r = stackalloc double[2]; Read(L, pos, VEC2, 2, r); x = (float)r[0]; y = (float)r[1]; }

        [Patch("azurlane.tolua.main", "LuaInterface.LuaDLL", "tolua_getvec3", 5)]
        public static void GetVec3(IntPtr L, int pos, out float x, out float y, out float z) { double* r = stackalloc double[3]; Read(L, pos, VEC3, 3, r); x = (float)r[0]; y = (float)r[1]; z = (float)r[2]; }

        [Patch("azurlane.tolua.main", "LuaInterface.LuaDLL", "tolua_getvec4", 6)]
        public static void GetVec4(IntPtr L, int pos, out float x, out float y, out float z, out float w) { double* r = stackalloc double[4]; Read(L, pos, VEC4, 4, r); x = (float)r[0]; y = (float)r[1]; z = (float)r[2]; w = (float)r[3]; }

        [Patch("azurlane.tolua.main", "LuaInterface.LuaDLL", "tolua_getquat", 6)]
        public static void GetQuaternion(IntPtr L, int pos, out float x, out float y, out float z, out float w) { double* r = stackalloc double[4]; Read(L, pos, QUATERNION, 4, r); x = (float)r[0]; y = (float)r[1]; z = (float)r[2]; w = (float)r[3]; }

        [Patch("azurlane.tolua.main", "LuaInterface.LuaDLL", "tolua_getclr", 6)]
        public static void GetColor(IntPtr L, int pos, out float r, out float g, out float b, out float a) { double* c = stackalloc double[4]; Read(L, pos, COLOR, 4, c); r = (float)c[0]; g = (float)c[1]; b = (float)c[2]; a = (float)c[3]; }

        [Patch("azurlane.tolua.main", "LuaInterface.LuaDLL", "tolua_getlayermask", 2)]
        public static int GetLayerMask(IntPtr L, int pos) { if (LuaDLL.lua_isnumber(L, pos) != 0) return LuaDLL.tolua_tointeger(L, pos); double r; Read(L, pos, LAYERS, 1, &r); return (int)(long)r; }
    }

    /// <summary>
    /// Mono throws an exception at malformed text, and a phone doesn't: a letter cut in half that comes from Lua
    /// (bytes that aren't UTF-8) or half an emoji that leaves C#. The broken part goes through as "�".
    /// </summary>
    public static class Strings
    {
        [DllImport("tolua", EntryPoint = "lua_pushstring", CallingConvention = CallingConvention.Cdecl)]
        static extern void Push(IntPtr L, string s);
        [DllImport("tolua", EntryPoint = "tolua_error", CallingConvention = CallingConvention.Cdecl)]
        static extern int Fail(IntPtr L, string s);

        static string Repair(string s) { return Encoding.UTF8.GetString(Encoding.UTF8.GetBytes(s)); }

        [Patch("azurlane.tolua.main", "LuaInterface.LuaDLL", "lua_ptrtostring", 2)]
        public static string FromLua(IntPtr s, int n)
        {
            try { return Marshal.PtrToStringAnsi(s, n); }
            catch (ArgumentException) { var b = new byte[n]; Marshal.Copy(s, b, 0, n); return Encoding.UTF8.GetString(b); }
        }

        [Patch("azurlane.tolua.main", "LuaInterface.LuaDLL", "lua_pushstring", 2)]
        public static void PushString(IntPtr L, string s) { try { Push(L, s); } catch (ArgumentException) { Push(L, Repair(s)); } }

        [Patch("azurlane.tolua.main", "LuaInterface.LuaDLL", "tolua_error", 2)]
        public static int Error(IntPtr L, string s) { try { return Fail(L, s); } catch (ArgumentException) { return Fail(L, Repair(s)); } }
    }
}
