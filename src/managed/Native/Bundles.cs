using System;
using System.Collections;
using System.Collections.Generic;
using System.IO;
using System.Threading.Tasks;
using UnityEngine;
using YongShi.BundleWizardRuntime;

namespace Native
{
    /// <summary>
    /// The game's bundles. Whoever asks about one, reads it or opens it goes through Exists, Read, Open, OpenAsync or
    /// FileFor: they are the only ones that know where bundles are kept. First the overlay (Overlay) and then the
    /// converted client (tools/bundles.py).
    /// </summary>
    public static class Bundles
    {
        static string root;

        public static string Root { get { return root ?? (root = Application.persistentDataPath + "/AssetBundles/"); } }

        static Task<HashSet<string>> present;

        /// <summary>Reads, on another thread, the names of what the shared folder has (tools/bundles.py writes them).</summary>
        public static void Prepare()
        {
            string f = Root + "list.txt";
            if (File.Exists(f)) present = Task.Run(() => new HashSet<string>(File.ReadAllLines(f), StringComparer.OrdinalIgnoreCase));
        }

        /// <summary>
        /// The game asks about each bundle several times, even when it already has it open, and Windows takes half a
        /// millisecond to answer: 1.2 to 1.8 s of loading the island and the rooms. What is on the list is answered
        /// from memory; for the rest the disk is looked at, as always.
        /// </summary>
        public static bool Exists(string path)
        {
            if (path == null) return false;
            string r = path.Replace('\\', '/');
            if (present != null && r.StartsWith(Root, StringComparison.OrdinalIgnoreCase))
            {
                string shortName = r.Substring(Root.Length);
                if (Overlay.Has(shortName) || present.Result.Contains(shortName)) return true;
            }
            return File.Exists(Overlay.Locate(path));
        }

        public static byte[] Read(string path) { return File.ReadAllBytes(Overlay.Locate(path)); }

        /// <summary>For whoever opens it by itself: videos and tables.</summary>
        public static string FileFor(string path) { return Overlay.Locate(path); }

        // through the form with three arguments, which isn't replaced
        [Patch("UnityEngine.AssetBundleModule", "UnityEngine.AssetBundle", "LoadFromFile", 1)]
        public static AssetBundle Open(string path) { return AssetBundle.LoadFromFile(Overlay.Locate(path), 0, 0); }

        [Patch("UnityEngine.AssetBundleModule", "UnityEngine.AssetBundle", "LoadFromFileAsync", 1)]
        public static AssetBundleCreateRequest OpenAsync(string path)
        {
            var request = AssetBundle.LoadFromFileAsync(Overlay.Locate(path), 0, 0);
            if (++pending >= Many) lastBatch = Time.realtimeSinceStartup;
            request.completed += _ => pending--;
            return request;
        }

        // the game asks for one or two at a time while playing; a load asks for dozens
        const int Many = 4;
        static int pending;
        static float lastBatch = -1;

        /// <summary>Whether a load is under way: several bundles are coming in, or just did.</summary>
        public static bool Loading { get { return pending >= Many || Time.realtimeSinceStartup - lastBatch < 0.2f; } }

        // ---- where the game asks

        [Patch("Assembly-CSharp", "LuaConfDataReader", "GetConfigPath", 1)]
        public static string TablePath(LuaConfDataReader self, string name) { return FileFor(Root + "sharecfgdata/" + name); }

        [Patch("azurlane.references", "YongShi.BundleWizardRuntime.PathUtil", "IsExistCacheByShortPath", 1)]
        public static bool ExistsShort(PathUtil self, string shortName) { return Exists(Application.persistentDataPath + "/" + shortName); }

        [Patch("azurlane.references", "YongShi.BundleWizardRuntime.PathUtil", "IsExistCacheByAbsPath", 1)]
        public static bool ExistsFull(PathUtil self, string path) { return Exists(path); }

        [Patch("azurlane.references", "YongShi.BundleWizardRuntime.PathUtil", "FileExists", 1)]
        public static bool ExistsFile(PathUtil self, string path) { return Exists(path); }

        /// <summary>The game asks for it for every bundle it opens (AssetBundleMgr): an error here leaves the load unfinished.</summary>
        [Patch("azurlane.references", "YongShi.BundleWizardRuntime.PathUtil", "GetFileSize", 1)]
        public static long Size(PathUtil self, string path)
        {
            var f = new FileInfo(Overlay.Locate(path));
            return f.Exists ? f.Length : 0;
        }

        [Patch("azurlane.references", "YongShi.BundleWizardRuntime.PathUtil", "ReadAllBytes", 1)]
        public static byte[] ReadBytes(PathUtil self, string path) { return Read(path); }

        [Patch("azurlane.references", "YongShi.BundleWizardRuntime.PathUtil", "ReadAllText", 1)]
        public static string ReadText(PathUtil self, string path) { return new StreamReader(new MemoryStream(Read(path))).ReadToEnd(); }

        [Patch("azurlane.references", "YongShi.BundleWizardRuntime.PathUtil", "ReadAllLines", 1)]
        public static string[] ReadLines(PathUtil self, string path)
        {
            var r = new List<string>();
            using (var t = new StreamReader(new MemoryStream(Read(path)))) for (string l; (l = t.ReadLine()) != null;) r.Add(l);
            return r.ToArray();
        }

        [Patch("azurlane.references", "YongShi.BundleWizardRuntime.PathUtil", "GetPlatformName", 1)]
        public static string Platform(PathUtil self, RuntimePlatform p) { return "android"; }

        /// <summary>The bundles come from this PC: there are no groups to download.</summary>
        [Patch("Assembly-CSharp", "YongShi.BundleWizardRuntime.GroupHelper", "IsAllGroupVerLastest", 0)]
        public static bool GroupsUpToDate() { return true; }

        /// <summary>The game checks the Lua and the dependencies by md5 against the CDN's list.</summary>
        [Patch("Assembly-CSharp", "YongShi.BundleWizardRuntime.DownloadMgr", "VerifyResources", 6)]
        public static IEnumerator Verify(DownloadMgr self, string[] which, Action<float> a, Action ok, Action<Action<bool>, string> b, Action<float> c, Action d)
        {
            Debug.Log("[native] verification skipped: " + string.Join(", ", which));
            ok();
            yield break;
        }
    }
}
