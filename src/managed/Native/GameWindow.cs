using System.Collections;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using UnityEngine;

namespace Native
{
    /// <summary>
    /// The game's window. F11 switches between window and full screen, like Alt+Enter, which is the engine's. Unity
    /// remembers the size and the mode; this remembers which monitor, where, and whether it was maximized: the engine
    /// reopens it as a normal window the size of the monitor, with its foot under the taskbar.
    /// </summary>
    public class GameWindow : MonoBehaviour
    {
        /// <summary>On this exit code the launcher opens the game again.</summary>
        const int Restart = 42;
        const float SaveEvery = 60;
        const string PlaceKey = "native.window";
        static GameWindow instance;
        static int width = 1600, height = 900;   // of the normal window
        static bool maximized;                    // maximized, now or before going full screen
        int seenWidth, seenHeight;
        float savedAt, checkedAt;

        void Start()
        {
            instance = this;
            var p = PlayerPrefs.GetString(PlaceKey).Split('|');
            if (p.Length < 3) return;
            if (p.Length > 4) { width = int.Parse(p[3]); height = int.Parse(p[4]); }
            maximized = p.Length > 5 && p[5] == "1";
            foreach (var m in Monitors())
                if (m.name == p[0]) Screen.MoveMainWindowTo(m, new Vector2Int(Mathf.Clamp(int.Parse(p[1]), 0, m.width - 200), Mathf.Clamp(int.Parse(p[2]), 0, m.height - 200)));
            if (Screen.fullScreen) return;
            if (maximized) StartCoroutine(ToWindow()); else Measure();
        }

        /// <summary>From here on the preferences are written at once: after this Windows kills the thread that writes them.</summary>
        [DllImport("PORTATIL")] static extern void PreferencesLeaving();

        void OnApplicationQuit() { Remember(); PlayerPrefs.Save(); PreferencesLeaving(); }

        static void Remember()
        {
            if (Win32Window.Minimized) return; // it is on no monitor: the previous place stays
            var at = Screen.mainWindowPosition;
            PlayerPrefs.SetString(PlaceKey, Screen.mainWindowDisplayInfo.name + "|" + at.x + "|" + at.y + "|" + width + "|" + height + "|" + (maximized ? 1 : 0));
        }

        void Measure()
        {
            if (Win32Window.Minimized) return;
            seenWidth = Screen.width; seenHeight = Screen.height;
            maximized = Win32Window.Maximized;
            if (!maximized) { width = seenWidth; height = seenHeight; }
        }

        void Update()
        {
            if (Input.GetKeyDown(KeyCode.F11)) FullScreen(!Screen.fullScreen);
            if (!Screen.fullScreen && !resizing && (Screen.width != seenWidth || Screen.height != seenHeight)) Measure();
            // the game saves when it is paused, which never happens here: this way a power cut loses a minute of
            // settings at most
            if (Time.unscaledTime - savedAt > SaveEvery) { savedAt = Time.unscaledTime; Remember(); PlayerPrefs.Save(); }
            if (ServerTables.Changed && Time.unscaledTime - checkedAt > 1) { checkedAt = Time.unscaledTime; OfferRestart(); }
        }

        public static List<DisplayInfo> Monitors() { var m = new List<DisplayInfo>(); Screen.GetDisplayLayout(m); return m; }

        /// <summary>Full screen is borderless, the size of the monitor; coming back, the window is as it was.</summary>
        public static void FullScreen(bool on)
        {
            if (on == Screen.fullScreen) return;
            if (!on) { instance.StartCoroutine(ToWindow()); return; }
            var m = Screen.mainWindowDisplayInfo;
            Screen.SetResolution(m.width, m.height, FullScreenMode.FullScreenWindow);
        }

        static bool resizing;

        /// <summary>
        /// To a window, at its own size; if it was maximized, it is maximized after taking that size, which is the
        /// one it goes back to.
        /// </summary>
        static IEnumerator ToWindow()
        {
            resizing = true;
            Screen.SetResolution(width, height, FullScreenMode.Windowed);
            for (int i = 0; i < 3 || i < 60 && (Screen.width != width || Screen.height != height); i++) yield return null;
            if (maximized) { Win32Window.Maximized = true; yield return null; yield return null; }
            resizing = false;
            instance.Measure();
        }

        public static void Resize(int w, int h)
        {
            Win32Window.Maximized = maximized = false;
            width = w; height = h;
            Screen.SetResolution(w, h, FullScreenMode.Windowed);
        }

        public static void MoveTo(int which)
        {
            var m = Monitors();
            if (which < 0 || which >= m.Count) return;
            Screen.MoveMainWindowTo(m[which], new Vector2Int((m[which].width - Screen.width) / 2, (m[which].height - Screen.height) / 2));
        }

        /// <summary>With the commander inside and no other message on top, offers to open the game again.</summary>
        static void OfferRestart()
        {
            var lua = LuaScriptMgr.Inst.luaState;
            if (lua["NATIVE_RESTART"] != null) { ServerTables.Changed = false; Application.Quit(Restart); return; }
            lua.DoString(@"
                local player, box = getProxy(PlayerProxy), pg.MsgboxMgr.GetInstance()
                if NATIVE_ASKED or not (player and player:getInited()) or box._go.activeSelf then return end
                NATIVE_ASKED = true
                box:ShowMsgBox({
                    content = 'The server now has other game tables (another rotation, other rules or a new day), and the game only reads them when it starts. Restart the game now?',
                    onYes = function() NATIVE_RESTART = true end
                })", "native");
        }
    }
}
