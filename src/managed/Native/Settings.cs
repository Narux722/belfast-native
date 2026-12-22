using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using LuaInterface;
using UnityEngine;
using UnityEngine.Rendering;
using UnityEngine.Rendering.Universal;

namespace Native
{
    /// <summary>
    /// What the Graphics and Keys pages of the settings offer and a phone doesn't have. lua/01-settings.lua draws the
    /// pages; this is what each option does. Each one is a number with a name, kept with the game's own settings, and
    /// takes effect at once and again the next time the game opens. The Lua keeps the 3D ones, because the room and
    /// the island have their own.
    /// </summary>
    public class Settings : MonoBehaviour
    {
        class Option { public int initial; public Action<int> apply; }

        static readonly Dictionary<string, Option> options = new Dictionary<string, Option>
        {
            // the game's own key: its frame rate page and this one are the same thing
            { "fps_limit", new Option { initial = 60, apply = v => { FrameRate.Chosen = v; FrameRate.Apply(); } } },
            { "native.vsync", new Option { initial = 1, apply = v => { FrameRate.VSync = v == 1; FrameRate.Apply(); } } },
            { "native.background", new Option { initial = 0, apply = v => { FrameRate.Background = v; FrameRate.Apply(); } } },
            { "native.counter", new Option { initial = 0, apply = v => { counter.enabled = v == 1; } } },
            { "native.mute", new Option { initial = 0, apply = v => { mute = v == 1; Mute(!Application.isFocused); } } },
            { "native.filtering", new Option { initial = 16, apply = Filter } },
            { "native.smooth", new Option { initial = 0, apply = v => { } } }, // lua/06-motion.lua reads it
        };

        [Before("Assembly-CSharp", "GameMain", "Start", 0)]
        public static void Install(GameMain g)
        {
            var o = new GameObject("Native.Settings");
            DontDestroyOnLoad(o);
            o.AddComponent<Settings>();
        }

        static FrameCounter counter;

        void Awake()
        {
            counter = gameObject.AddComponent<FrameCounter>();
            foreach (var o in options) o.Value.apply(Get(o.Key));
            FrameRate.Told = Mathf.Min(60, FrameRate.Chosen);
            RenderScale.Install();
            InvokeRepeating("Watch", 2, 2);
        }

        int hz;

        /// <summary>What changes without notice: the window moves to another monitor, or the game loads its sound categories.</summary>
        void Watch() { if (hz != FrameRate.MonitorRate) { hz = FrameRate.MonitorRate; FrameRate.Apply(); } Mute(!Application.isFocused); }

        void OnApplicationFocus(bool focused) { FrameRate.Apply(); Mute(!focused); }

        static bool mute, muted;

        /// <summary>
        /// Silence while the window is in the background: the four categories the game gives a volume to. Until it
        /// loads them, a few seconds after opening, muting them does nothing, so Watch insists until it takes.
        /// </summary>
        static void Mute(bool away)
        {
            bool now = mute && away;
            if (now == muted) return;
            foreach (var c in new[] { "Category_BGM", "Category_SE", "Category_CV", "Mute_Other_CV" }) CriWare.CriAtomExCategory.Mute(c, now);
            muted = CriWare.CriAtomExCategory.IsMuted("Category_BGM");
        }

        static int Get(string name) { return PlayerPrefs.GetInt(name, options[name].initial); }

        static void Set(string name, int value)
        {
            PlayerPrefs.SetInt(name, value);
            options[name].apply(value);
        }

        /// <summary>
        /// Anisotropic: textures seen at an angle (the floor, the sea, the walls) stay sharp. 0 is what each texture
        /// brings from the phone, almost always nothing.
        /// </summary>
        static void Filter(int level)
        {
            QualitySettings.anisotropicFiltering = level > 0 ? AnisotropicFiltering.ForceEnable : AnisotropicFiltering.Enable;
            Texture.SetGlobalAnisotropicFilteringLimits(level > 0 ? level : -1, level > 0 ? 16 : -1);
        }

        // ---- for the Lua: NativeSettings.Get("fps_limit")

        internal static readonly Dictionary<string, LuaCSFunction> ForLua = new Dictionary<string, LuaCSFunction>
        {
            { "Get", L => { LuaDLL.lua_pushinteger(L, Get(ToLua.CheckString(L, 1))); return 1; } },
            { "Set", L => { Set(ToLua.CheckString(L, 1), (int)LuaDLL.luaL_checknumber(L, 2)); return 0; } },
            { "Restore", L => { foreach (var o in options) Set(o.Key, o.Value.initial); return 0; } },
            // full screen, width, height, the monitor's frame rate, its width and height, which monitor, "name|name"
            { "Display", L => { var m = Screen.mainWindowDisplayInfo; var monitors = GameWindow.Monitors(); LuaDLL.lua_pushboolean(L, Screen.fullScreen); LuaDLL.lua_pushinteger(L, Screen.width); LuaDLL.lua_pushinteger(L, Screen.height);
                LuaDLL.lua_pushinteger(L, FrameRate.MonitorRate); LuaDLL.lua_pushinteger(L, m.width); LuaDLL.lua_pushinteger(L, m.height); LuaDLL.lua_pushinteger(L, monitors.IndexOf(m) + 1);
                LuaDLL.lua_pushstring(L, string.Join("|", monitors.Select(x => x.name))); return 8; } },
            { "FullScreen", L => { GameWindow.FullScreen(LuaDLL.lua_toboolean(L, 1)); return 0; } },
            { "Resize", L => { GameWindow.Resize((int)LuaDLL.luaL_checknumber(L, 1), (int)LuaDLL.luaL_checknumber(L, 2)); return 0; } },
            { "MoveTo", L => { GameWindow.MoveTo((int)LuaDLL.luaL_checknumber(L, 1) - 1); return 0; } },
            { "Sixty", L => { FrameRate.Sixty = LuaDLL.lua_toboolean(L, 1); FrameRate.Apply(); return 0; } },
            { "Scale", L => { RenderScale.Set((int)LuaDLL.luaL_checknumber(L, 1)); return 0; } },
            { "Columns", L => { var g = (UnityEngine.UI.GridLayoutGroup)ToLua.ToObject(L, 1); g.constraint = UnityEngine.UI.GridLayoutGroup.Constraint.FixedColumnCount; g.constraintCount = (int)LuaDLL.luaL_checknumber(L, 2); return 0; } },
            { "Icon", L => { ToLua.Push(L, Icon(ToLua.CheckString(L, 1))); return 1; } },
        };

        static readonly Dictionary<string, Sprite> icons = new Dictionary<string, Sprite>();

        /// <summary>One of our icons, from lua/icons.</summary>
        static Sprite Icon(string name)
        {
            Sprite s;
            if (icons.TryGetValue(name, out s)) return s;
            var t = new Texture2D(2, 2, TextureFormat.RGBA32, false) { wrapMode = TextureWrapMode.Clamp };
            t.LoadImage(File.ReadAllBytes(Path.Combine(Startup.Folder, "lua/icons/" + name + ".png")));
            return icons[name] = Sprite.Create(t, new Rect(0, 0, t.width, t.height), new Vector2(0.5f, 0.5f));
        }
    }

    /// <summary>
    /// How many frames per second. The lowest one rules: the chosen one, the one the game asks for (30 while it saves
    /// power in an auto battle) or the limit for the background. The screens that count frames instead of time
    /// (minigames; lua/01-settings.lua recognizes them) run at what the Lua was told. While bundles are coming in
    /// there is no limit: each step of a load waits for the next frame.
    /// </summary>
    public static class FrameRate
    {
        public static int Chosen = 60, Background;

        /// <summary>
        /// What the Lua is told: 60, or 30 if the game started with that limit. Fifteen minigame scripts ask only
        /// once, when their script loads, and Fushun 3 advances by that count: it doesn't change until the game is
        /// opened again.
        /// </summary>
        public static int Told = 60;
        static int requested = int.MaxValue;
        public static bool VSync, Sixty, Loading;

        /// <summary>The refresh rate of the monitor the window is on.</summary>
        public static int MonitorRate { get { return Mathf.RoundToInt((float)Screen.mainWindowDisplayInfo.refreshRate.value); } }

        public static void Apply()
        {
            int n = Mathf.Min(Mathf.Max(Chosen, 30), requested), hz = MonitorRate;
            if (Sixty) n = Told;
            else if (Loading) { QualitySettings.vSyncCount = 0; Application.targetFrameRate = 1000; return; }
            bool away = Background > 0 && !Application.isFocused;
            if (away) n = Mathf.Min(n, Background);
            // VSync only knows fractions of the monitor's rate: 144, 72, 48... and with the window covered it waits
            // for nobody.
            bool sync = VSync && !away && Application.isFocused && hz >= n && hz % n == 0 && hz / n <= 4;
            QualitySettings.vSyncCount = sync ? hz / n : 0;
            Application.targetFrameRate = n;
        }

        // The Lua asks and sets through here.

        [Patch("Assembly-CSharp", "UnityEngine_ApplicationWrap", "get_targetFrameRate", 1)]
        public static int Answer(IntPtr L) { LuaDLL.lua_pushinteger(L, Mathf.Min(Told, requested)); return 1; }

        /// <summary>The game asks for 30 to save power in an auto battle, and for 60 when that ends.</summary>
        [Patch("Assembly-CSharp", "UnityEngine_ApplicationWrap", "set_targetFrameRate", 1)]
        public static int Request(IntPtr L)
        {
            int v = (int)LuaDLL.luaL_checknumber(L, 2);
            // when it ends it gives back what it had read, which is also 30 if the game started at 30: that isn't a
            // request
            requested = v < Told ? v : int.MaxValue;
            Apply();
            return 0;
        }
    }

    /// <summary>Frames per second and the longest frame of the last half second, at the top left.</summary>
    public class FrameCounter : MonoBehaviour
    {
        float since, worst;
        int count;
        string text = "";
        GUIStyle style;

        void Update()
        {
            count++; worst = Mathf.Max(worst, Time.unscaledDeltaTime);
            float elapsed = Time.unscaledTime - since;
            if (elapsed < 0.5f) return;
            text = (count / elapsed).ToString("0") + " FPS   " + (worst * 1000).ToString("0") + " ms";
            since = Time.unscaledTime; count = 0; worst = 0;
        }

        void OnGUI()
        {
            if (Event.current.type != EventType.Repaint) return;
            if (style == null) style = new GUIStyle(GUI.skin.label) { fontStyle = FontStyle.Bold };
            style.fontSize = Mathf.Max(12, Screen.height / 45);
            style.normal.textColor = Color.black;
            GUI.Label(new Rect(7, 5, 400, 60), text, style);
            style.normal.textColor = Color.white;
            GUI.Label(new Rect(6, 4, 400, 60), text, style);
        }
    }

    /// <summary>
    /// The scale of the 3D (rooms and island), in hundredths of the window. The other 3D options are the game's
    /// (GlobalQualitySettings); what makes more than 100 % work is in Supersampling.cs.
    /// </summary>
    public static class RenderScale
    {
        static float scale = 1;
        static readonly UniversalRenderPipelineOverrideGlobalConfig.OnCameraDataInitializedDelegate ours = OnCamera;

        public static void Set(int percent) { scale = percent / 100f; }

        public static void Install()
        {
            // the game writes it again every time one of its options is touched
            RenderPipelineManager.beginContextRendering += (c, cameras) =>
            {
                var u = UniversalRenderPipeline.asset;
                if (u != null && u.renderScale != scale) u.renderScale = scale;
            };
            UniversalRenderPipelineOverrideGlobalConfig.OnCameraDataInitialized += ours;
        }

        /// <summary>
        /// Above 100 % the texture was already asked for at the larger size (Supersampling.cs): from here on it is
        /// just a larger window. The studio's code would multiply again.
        /// </summary>
        static void OnCamera(ref CameraData c) { if (c.renderType == CameraRenderType.Base && c.renderScale > 1) c.renderScale = 1; }
    }
}
