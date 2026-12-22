using System;
using System.Collections;
using System.Collections.Generic;
using System.IO;
using System.Runtime.InteropServices;
using LuaInterface;
using UnityEngine;
using YongShi.BundleWizardRuntime;

namespace Native
{
    /// <summary>
    /// What Android provides on a phone, done the way a PC does it. The rule: nothing is left waiting for a callback
    /// that never comes on Windows; one that makes no sense is answered at once.
    /// </summary>
    public class Phone : MonoBehaviour
    {
        [Patch("Assembly-CSharp", "GameMain", "InitSDK", 0)]
        public static void Install(GameMain g)
        {
            // As in the emulator: losing the focus neither pauses the battle nor cuts the music.
            Application.runInBackground = true;
            var o = new GameObject("Native.Phone");
            DontDestroyOnLoad(o);
            o.AddComponent<Phone>();
        }

        /// <summary>A short message of the game's (lua/10-phone.lua defines it).</summary>
        public static void Notice(string text)
        {
            Debug.Log("[native] notice: " + text);
            if (LuaScriptMgr.Inst != null) LuaScriptMgr.Inst.CallFunction("NativeNotice", text);
        }

        /// <summary>
        /// Our changes to the Lua: the files of lua/, in the order of their names. They run only once, with the game
        /// loaded and before the login (StoreSdk). If one fails, the rest go on.
        /// </summary>
        public static void ApplyLua()
        {
            string c = Path.Combine(Startup.Folder, "lua");
            if (!Directory.Exists(c)) return;
            Give("NativeSettings", Settings.ForLua);
            Give("NativeKeys", Keys.ForLua);
            var files = Directory.GetFiles(c, "*.lua");
            Array.Sort(files, StringComparer.Ordinal);
            foreach (var f in files)
                try { LuaScriptMgr.Inst.luaState.DoString(File.ReadAllText(f), "native/" + Path.GetFileName(f)); Debug.Log("[native] lua " + Path.GetFileName(f)); }
                catch (Exception e) { Debug.LogError("[native] lua " + Path.GetFileName(f) + ": " + e.Message); }
        }

        static readonly List<LuaCSFunction> given = new List<LuaCSFunction>(); // Lua doesn't hold on to them

        /// <summary>
        /// A table of ours for the Lua. No pcall sees an exception that gets out uncaught: it jumps over the Lua, the
        /// rest of that frame is lost and its stack is fuller every time. This way it is a Lua error like any other.
        /// </summary>
        static void Give(string table, Dictionary<string, LuaCSFunction> functions)
        {
            var l = LuaScriptMgr.Inst.luaState;
            l.BeginModule(null);
            l.BeginModule(table);
            foreach (var pair in functions)
            {
                var run = pair.Value;
                LuaCSFunction f = L => { try { return run(L); } catch (Exception e) { return LuaDLL.toluaL_exception(L, e); } };
                given.Add(f);
                l.RegFunction(pair.Key, f);
            }
            l.EndModule();
            l.EndModule();
        }

        internal static Phone Instance;

        void Awake() { Instance = this; Win32Window.Find(); }

        /// <summary>
        /// What happens every frame. It replaces the game's GameMain.Update, which looked at Back and at the debug
        /// panel.
        /// </summary>
        [Patch("Assembly-CSharp", "GameMain", "Update", 0)]
        public static void EachFrame(GameMain g)
        {
            Keys.EachFrame(); Wheel.EachFrame(); Island.EachFrame();
            if (Keys.Pressed("screenshot")) Instance.StartCoroutine(Photos.CaptureWindow());
            if (!Keys.LuaReady && Keys.Pressed("back")) Back();
        }

        public static void Back()
        {
            if (LuaScriptMgr.Inst != null) LuaScriptMgr.Inst.CallFunction("OnApplicationExit", null);
            VersionMgr.Inst.BackPress();
        }

        void OnApplicationFocus(bool focused) { if (focused) Win32Window.Find(); }

        IEnumerator Start()
        {
            // The game believes what it would on an up-to-date phone: every resource group at the server's version
            // and nothing to download. Without a version, the foot of the login says 0.0.0 and the settings'
            // resources page doesn't open.
            foreach (var g in BundleWizard.Inst.GetAllGroups())
            {
                g.localVersion = g.serverVersion = new Version(0, 0, 0);
                g.toUpdate = new List<string[]>(); g.toDelete = new List<string[]>(); g.toDelAndUpdate = new List<string[]>();
                g.state = DownloadState.CheckToUpdate;
            }
            // With the request already made for the tables: that one insists until the server answers, and one that
            // has just opened or changed its rotation can take more than a minute.
            while (!ServerTables.Ready) yield return null;
            var r = ServerTables.Reply;
            if (r == null) { Debug.LogWarning("[native] the server didn't say its version"); yield break; }
            ServerTime.Set(r, ServerTables.SinceReply.Elapsed);
            foreach (var g in BundleWizard.Inst.GetAllGroups())
                foreach (var v in r.version)
                {
                    if (!v.StartsWith("$") || !v.StartsWith(g.GroupData.hashNamePrefix)) continue;
                    var p = v.Split('$');
                    g.SetV(g.GroupData.groupName == GroupMainHelper.DefaultGroupName ? new Version(int.Parse(p[2]), int.Parse(p[3]), int.Parse(p[4])) : new Version(0, 0, int.Parse(p[2])), v);
                    g.localVersion = g.serverVersion;
                }
            Debug.Log("[native] server version " + BundleWizard.Inst.GetGroupMgr(GroupMainHelper.DefaultGroupName).CurrentVersion);
        }
    }

    /// <summary>The window: keeping the PC awake and calling from the taskbar.</summary>
    public static class Win32Window
    {
        [StructLayout(LayoutKind.Sequential)]
        struct FlashInfo { public uint size; public IntPtr window; public uint flags, count, timeout; }

        [DllImport("user32.dll")] static extern IntPtr GetActiveWindow();
        [DllImport("user32.dll")] static extern bool FlashWindowEx(ref FlashInfo d);
        [DllImport("user32.dll")] static extern bool IsIconic(IntPtr v);
        [DllImport("user32.dll")] static extern bool IsZoomed(IntPtr v);
        [DllImport("user32.dll")] static extern bool ShowWindow(IntPtr v, int how);
        [DllImport("kernel32.dll")] static extern uint SetThreadExecutionState(uint state);

        static IntPtr window;
        static int timeout = SleepTimeout.SystemSetting;

        public static void Find() { var v = GetActiveWindow(); if (v != IntPtr.Zero) window = v; }

        public static bool Minimized { get { return window != IntPtr.Zero && IsIconic(window); } }

        public static bool Maximized
        {
            get { return window != IntPtr.Zero && IsZoomed(window); }
            set { if (window != IntPtr.Zero && value != IsZoomed(window)) ShowWindow(window, value ? 3 : 9); }
        }

        /// <summary>
        /// The game vibrates at the end of an auto battle or on getting a rare ship: here the taskbar button flashes,
        /// if someone is doing something else.
        /// </summary>
        public static void Flash()
        {
            if (Application.isFocused || window == IntPtr.Zero) return;
            var d = new FlashInfo { window = window, flags = 2 | 12, count = 3 }; // the taskbar button, until they come back
            d.size = (uint)Marshal.SizeOf(d);
            FlashWindowEx(ref d);
        }

        [Patch("UnityEngine.CoreModule", "UnityEngine.Screen", "set_sleepTimeout", 1)]
        public static void SetSleepTimeout(int seconds)
        {
            timeout = seconds;
            SetThreadExecutionState(seconds == SleepTimeout.NeverSleep ? 0x80000003 : 0x80000000); // continuous, system and display
        }

        /// <summary>Someone is playing: the countdown to turn the screen off starts again.</summary>
        internal static void InUse() { SetThreadExecutionState(3); }

        [Patch("UnityEngine.CoreModule", "UnityEngine.Screen", "get_sleepTimeout", 0)]
        public static int GetSleepTimeout() { return timeout; }
    }

    /// <summary>Links and the clipboard.</summary>
    public static class Outside
    {
        /// <summary>The game doesn't go out to the internet: the link is copied for whoever wants to open it.</summary>
        [Patch("UnityEngine.CoreModule", "UnityEngine.Application", "OpenURL", 1)]
        public static void OpenLink(string url)
        {
            GUIUtility.systemCopyBuffer = url;
            Phone.Notice("This game stays offline. Link copied: " + url);
        }

        [Patch("Assembly-CSharp", "UniPasteBoard", "GetClipBoardString", 0)]
        public static string Paste() { return GUIUtility.systemCopyBuffer; }

        [Patch("Assembly-CSharp", "UniPasteBoard", "SetClipBoardString", 1)]
        public static void Copy(string text) { GUIUtility.systemCopyBuffer = text; }
    }

    /// <summary>The game's photos: on a phone they go to the gallery, here to user/screenshots, as PNG.</summary>
    public static class Photos
    {
        public static void Save(string source)
        {
            try
            {
                var loaded = new Texture2D(2, 2);
                loaded.LoadImage(File.ReadAllBytes(source));
                // without transparency: the 3D ones have it, and viewers show holes
                var photo = new Texture2D(loaded.width, loaded.height, TextureFormat.RGB24, false);
                photo.SetPixels32(loaded.GetPixels32());
                Write(photo);
                UnityEngine.Object.Destroy(loaded);
            }
            catch (Exception e)
            {
                Debug.LogError("[native] the picture wasn't saved: " + e);
                YSToolCore.YsToolEvent.Instance.HandleSavePhoto(false, e.Message);
                return;
            }
            YSToolCore.YsToolEvent.Instance.HandleSavePhoto(true, "");
        }

        static void Write(Texture2D photo)
        {
            string c = Path.Combine(Startup.Folder, "user/screenshots");
            Directory.CreateDirectory(c);
            File.WriteAllBytes(Path.Combine(c, "AzurLane " + DateTime.Now.ToString("yyyy-MM-dd HH.mm.ss") + ".png"), photo.EncodeToPNG());
            UnityEngine.Object.Destroy(photo);
        }

        /// <summary>The whole window, with the key. ReadPixels and not ScreenCapture, which brightens the image.</summary>
        internal static IEnumerator CaptureWindow()
        {
            yield return new WaitForEndOfFrame();
            var photo = new Texture2D(Screen.width, Screen.height, TextureFormat.RGB24, false);
            photo.ReadPixels(new Rect(0, 0, Screen.width, Screen.height), 0, 0);
            Write(photo);
            Phone.Notice("Saved in user/screenshots");
        }

        /// <summary>The camera is never opened; the photo screen shows the ship over her background.</summary>
        [Patch("Assembly-CSharp", "WebCam", "Start", 0)]
        public static void NoCamera(WebCam w) { }

        [Patch("Assembly-CSharp", "ARChecker", "StartCheck", 1)]
        public static void NoAR(ARChecker a, Action<int> then) { if (then != null) then(-1); }
    }

    /// <summary>Real Android (JNI): those calls don't exist on Windows.</summary>
    public static class NoAndroid
    {
        [Patch("Assembly-CSharp", "PermissionMgr", "CheckPermissionGranted", 1)]
        public static bool IsGranted(PermissionMgr p, string which) { return true; }

        [Patch("Assembly-CSharp", "PermissionMgr", "ApplyPermission", 1)]
        public static void Request(PermissionMgr p, string[] which) { foreach (var c in which) p.OnPermissionRequestResult(c); }

        [Patch("Assembly-CSharp", "PermissionMgr", "OpenDetailSetting", 0)]
        public static void OpenSettings(PermissionMgr p) { }

        [Patch("Assembly-CSharp", "YSNormalTool.OtherTool", "GetAndroidBuildVersion", 0)]
        public static int SdkVersion() { return 34; }

        [Patch("Assembly-CSharp", "YSNormalTool.OtherTool", "OpenAndroidIntent", 1)]
        public static void OpenIntent(string which) { }

        [Patch("Assembly-CSharp", "YSNormalTool.NotificationTool", "CanScheduleExactAlarms", 0)]
        public static bool AlarmsAllowed() { return true; }

        /// <summary>The APK's signature: the game only takes its md5 and sends it to the server.</summary>
        [Patch("Assembly-CSharp", "GameMain", "Slience", 0)]
        public static byte[] Signature(GameMain g) { return new byte[0]; }
    }

    /// <summary>
    /// The gyroscope moves the background and the eyes of some Live2Ds when the phone is tilted. On a PC the pointer
    /// tilts it: straight in the middle of the window, all the way at its edge.
    /// </summary>
    public static class Tilt
    {
        static bool on;

        [Patch("UnityEngine.InputLegacyModule", "UnityEngine.Gyroscope", "get_enabled", 0)]
        public static bool IsEnabled(Gyroscope g) { return on; }

        [Patch("UnityEngine.InputLegacyModule", "UnityEngine.Gyroscope", "set_enabled", 1)]
        public static void SetEnabled(Gyroscope g, bool value) { on = value; }

        [Patch("UnityEngine.InputLegacyModule", "UnityEngine.Gyroscope", "get_attitude", 0)]
        public static Quaternion Attitude(Gyroscope g)
        {
            // live2ddrag.lua reaches its limit at 0.125
            var p = Input.mousePosition;
            return new Quaternion((Mathf.Clamp01(p.y / Screen.height) - 0.5f) / 4, (Mathf.Clamp01(p.x / Screen.width) - 0.5f) / 4, 0, 1);
        }
    }

    /// <summary>The phone's tools SDK. Every request that expects an answer gets it at once.</summary>
    public class NoPhoneSdk : YSToolCore.ISDK, YSDownloadCore.ISDK
    {
        static readonly NoPhoneSdk instance = new NoPhoneSdk();

        [Patch("Assembly-CSharp", "YSToolCore.YsToolSDK", "get_Instance", 0)]
        public static YSToolCore.ISDK Tools() { return instance; }

        [Patch("Assembly-CSharp", "YSDownloadCore.YsDownloadSDK", "get_Instance", 0)]
        public static YSDownloadCore.ISDK Downloads() { return instance; }

        static YSToolCore.YsToolEvent Events { get { return YSToolCore.YsToolEvent.Instance; } }

        // brightness: "mode,value", the way BrightnessTool splits it
        public void setScreenBrightness(float brightness) { }
        public string getBrightnessMode() { return "0,1"; }
        public void setBrightnessMode(int mode) { }
        public bool hasWriteSettingPermission() { return true; }

        public void openWebView(string url, bool isNeedCloseBtn, int screenOrientation) { Outside.OpenLink(url); if (Events.WebViewCloseEvent != null) Events.HandleWebViewClose(); }
        public void callWebView(string funcName, string callbackTag, string jsonData) { }
        public bool linkThirdApp(string url) { return false; }

        public void savePhotoToAlbum(string path) { Photos.Save(path); }
        public void SaveVideoToAlbum(string path) { Events.HandleSaveVideo(false, ""); }

        // no video recording; the game shows its screen again when it is told that it didn't start
        public bool IsRecording() { return false; }
        public void StartRecording(string filePath, int width, int height, int bitRate, int fps) { Events.HandleStartRecord(false); }
        public void StopRecording() { }

        public void ScheduleNotification(int msgId, string title, string content, long delay, string iconDrawableName) { }
        public void CancelNotification(int msgId) { }
        public void CancelAllNotification() { }

        public void CreateFolder(string path) { Directory.CreateDirectory(path); }
        public void DeleteFile(string filePath) { if (File.Exists(filePath)) File.Delete(filePath); }

        public void GetPermissionState(string permission) { Events.HandlePermissionState(YSToolCore.ToolsPermission.PERMISSION_GRANTED); }
        public void RequestPermissions(string[] permissions) { Events.HandleRequestPermission(permissions, new int[permissions.Length]); } // 0: granted
        public bool ShouldShowRequestPermissionRationale(string permission) { return false; }
        public void JumpSystemSetting() { }
        public void SetAppIcon(string targetAliasName, string[] allAliasNames) { }

        // Only the updater asks for a background download, and it doesn't run here.
        public void Download(string baseUrl, string fielRootDir, bool isRecordedMusic, string txtPath) { }
        public void Download(string baseUrl, string fielRootDir, string[] downloadList) { }
        public void CancelDownload() { }
        public void PauseDownload() { }
        public void SetSpeedMode(bool isLong) { }
        public void onPause() { }
        public void onResume() { }
        public void onDestroy() { }
    }
}

namespace UnityEngine
{
    // They exist on Android and not on Windows: vibration and the phone's full-screen video.
    public enum FullScreenMovieControlMode { Full, Minimal, CancelOnInput, Hidden }
    public enum FullScreenMovieScalingMode { None, AspectFit, AspectFill, Fill }
    public class Handheld
    {
        public static void Vibrate() { Native.Win32Window.Flash(); }
        public static bool PlayFullScreenMovie(string path, Color bgColor, FullScreenMovieControlMode controlMode) { return false; }
    }
}
