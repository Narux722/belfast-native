using System;
using System.Collections;
using System.IO;
using System.Reflection;
using UnityEngine;

namespace Native
{
    /// <summary>
    /// Marks a method that replaces one of the game's. Its arguments are the original's (the instance first, if it
    /// isn't static). src/patcher applies it to a copy of the DLL: the original body becomes a call to this one.
    /// </summary>
    [AttributeUsage(AttributeTargets.Method, AllowMultiple = true)]
    public class PatchAttribute : Attribute
    {
        public PatchAttribute(string assembly, string type, string method, int arguments) { }
    }

    /// <summary>Like Patch, but it is called first and the original goes on as it was.</summary>
    [AttributeUsage(AttributeTargets.Method, AllowMultiple = true)]
    public class BeforeAttribute : Attribute
    {
        public BeforeAttribute(string assembly, string type, string method, int arguments) { }
    }

    /// <summary>Like Before, but what it returns is the answer and the original doesn't run, unless it returns null.</summary>
    [AttributeUsage(AttributeTargets.Method, AllowMultiple = true)]
    public class ShortcutAttribute : Attribute
    {
        public ShortcutAttribute(string assembly, string type, string method, int arguments) { }
    }

    /// <summary>The player's data, next to the executable and not in AppData.</summary>
    public static class Paths
    {
        static string data;

        [Patch("UnityEngine.CoreModule", "UnityEngine.Application", "get_persistentDataPath", 0)]
        public static string Data()
        {
            if (data == null)
            {
                data = Path.Combine(Path.GetDirectoryName(Application.dataPath), "user/data").Replace('\\', '/');
                // the island keeps the picture of a theme there without checking that the folder exists: the room
                // editor creates it when it opens, and without having been there the island got stuck
                Directory.CreateDirectory(data + "/screen_scratch");
            }
            return data;
        }
    }

    /// <summary>What is read from the APK: on Windows there is no APK, everything is in folders.</summary>
    public static class NoApk
    {
        [Patch("BetterStreamingAssets", "BetterStreamingAssets", "Initialize", 0)]
        public static void Initialize() { }

        [Patch("BetterStreamingAssets", "BetterStreamingAssets", "GetFiles", 3)]
        public static string[] GetFiles(string path, string pattern, SearchOption option) { return new string[0]; }

        [Patch("BetterStreamingAssets", "BetterStreamingAssets", "FileExists", 1)]
        public static bool FileExists(string path) { return false; }
    }

    /// <summary>The "hotfix" DLLs are already in Managed: the loaded one is looked up instead of loading its bytes.</summary>
    public static class Hotfix
    {
        [Patch("Yongshi.BLHotUpdate.Runtime", "BLHX.HotUpdate.LoadDll", "LoadRuntimeByPath", 1)]
        public static IEnumerator LoadRuntimeByPath(string path)
        {
            string n = Path.GetFileNameWithoutExtension(path);
            if (n.EndsWith(".dll")) n = n.Substring(0, n.Length - 4);
            Assembly a = null;
            foreach (var x in AppDomain.CurrentDomain.GetAssemblies())
                if (string.Equals(x.GetName().Name, n, StringComparison.OrdinalIgnoreCase)) a = x;
            if (a == null) a = Assembly.Load(n);
            Debug.Log("[native] hotfix " + a.GetName().Name);
            BLHX.HotUpdate.LoadDll.OnDllLoaded(a);
            yield break;
        }

        [Patch("Yongshi.BLHotUpdate.Runtime", "BLHX.HotUpdate.LoadDll", "LoadAOTByPath", 1)]
        public static IEnumerator LoadAOTByPath(string path) { yield break; }
    }
}
