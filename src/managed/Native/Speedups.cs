using System;
using System.Collections;
using System.Reflection;
using System.Runtime.InteropServices;
using UnityEngine;
using UnityEngine.Rendering;
using UnityEngine.UI;

namespace Native
{
    /// <summary>
    /// What took time without giving anything, going by the profiler: the start and the loads. The part about the Lua
    /// collector is in lua/07-fast.lua.
    /// </summary>
    public class Speedups : MonoBehaviour
    {
        [DllImport("kernel32")] static extern IntPtr GetCurrentProcess();
        [DllImport("kernel32")] static extern bool SetPriorityClass(IntPtr process, uint priority);
        const uint AboveNormal = 0x8000;

        /// <summary>Before the first scene.</summary>
        public static void Begin()
        {
            // otherwise, with the PC busy with something else, the game loses half its frames
            SetPriorityClass(GetCurrentProcess(), AboveNormal);
            // Unity's splash screen has no logo: it is half a second of plain background
            SplashScreen.Stop(SplashScreen.StopBehavior.StopImmediate);
            Bundles.Prepare();
            DontDestroyOnLoad(new GameObject("Native.Speedups", typeof(Speedups)));
        }

        // ---- loading without waiting for the next frame

        /// <summary>
        /// Each step of a load goes on in the next frame. At 60 per second, the island and the rooms spent between a
        /// quarter and half of their load waiting: while bundles come in, there is no limit.
        /// </summary>
        void Update()
        {
            if (FrameRate.Loading == Bundles.Loading) return;
            FrameRate.Loading = Bundles.Loading;
            FrameRate.Apply();
        }

        // ---- the start

        /// <summary>
        /// The logos at the start. The game played them whole, about six seconds, even if the load had finished: now
        /// they last as long as the load.
        /// </summary>
        [Patch("Assembly-CSharp", "SplashPanel", "Splash", 1)]
        public static void Logos(SplashPanel self, Action done)
        {
            if (self.items == null || self.items.Length == 0) { done(); return; }
            self.StartCoroutine(ShowLogos(self, done));
        }

        static IEnumerator ShowLogos(SplashPanel self, Action done)
        {
            const float each = 1.5f, fadeIn = 0.3f;
            var prepared = typeof(LuaScriptMgr).GetField("statePrepared", BindingFlags.Instance | BindingFlags.NonPublic);
            float since = Time.realtimeSinceStartup;
            // the tables too: if the server has just opened, waiting for them later freezes the window
            while (LuaScriptMgr.Inst == null || !(bool)prepared.GetValue(LuaScriptMgr.Inst) || !ServerTables.Ready)
            {
                float t = Time.realtimeSinceStartup - since;
                int which = Mathf.Min((int)(t / each), self.items.Length - 1);
                for (int i = 0; i < self.items.Length; i++) self.items[i].SetActive(i == which);
                foreach (var image in self.items[which].GetComponentsInChildren<Image>())
                    image.color = new Color(image.color.r, image.color.g, image.color.b, Mathf.Clamp01((t - which * each) / fadeIn));
                yield return null;
            }
            done();
        }

        /// <summary>The game puts them in a dictionary; sorting 98 thousand names first took it a second.</summary>
        [Patch("Unity.ScriptableBuildPipeline", "UnityEngine.Build.Pipeline.CompatibilityAssetBundleManifest", "GetAllAssetBundles", 0)]
        public static string[] BundleNames(UnityEngine.Build.Pipeline.CompatibilityAssetBundleManifest self)
        {
            var all = ((IDictionary)typeof(UnityEngine.Build.Pipeline.CompatibilityAssetBundleManifest).GetField("m_Details", BindingFlags.Instance | BindingFlags.NonPublic).GetValue(self)).Keys;
            var names = new string[all.Count];
            all.CopyTo(names, 0);
            return names;
        }

        // URP's debug panel, which can't be opened: building it took half a second
        [Patch("Unity.RenderPipelines.Core.Runtime", "UnityEngine.Rendering.DebugDisplaySettingsUI", "RegisterDebug", 1)]
        public static void NoDebugPanel(DebugDisplaySettingsUI self, IDebugDisplaySettings settings) { }

        [Patch("Unity.RenderPipelines.Core.Runtime", "UnityEngine.Rendering.DebugDisplaySettingsUI", "UnregisterDebug", 0)]
        public static void NoDebugPanel(DebugDisplaySettingsUI self) { }

        // ---- the Lua collector, little by little (lua/07-fast.lua)

        [Patch("azurlane.references", "LuaScriptMgr", "LuaGC", 0)]
        public static void CollectLua(LuaScriptMgr self)
        {
            if (self.luaState != null) self.luaState.DoString("if NativeCollect then NativeCollect(true) end", "native");
        }
    }
}
