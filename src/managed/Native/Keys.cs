using System;
using System.Collections.Generic;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;
using LuaInterface;
using UnityEngine;
using UnityEngine.EventSystems;
using UnityEngine.InputSystem;
using UnityEngine.InputSystem.LowLevel;
using UnityEngine.UI;

namespace Native
{
    /// <summary>
    /// The keyboard and the gamepad, by actions. The game doesn't look at keys: it asks for an action ("action1",
    /// "up") and this knows which key does it. They are changed on the settings page or in user/keys.txt, one line
    /// per action (action1=J,PadX), read when the game starts.
    ///
    /// A key is Unity's (KeyCode: A, Space, UpArrow, Mouse3) or a gamepad's (Pad: PadA, PadStart).
    /// </summary>
    public static class Keys
    {
        public class KeyAction
        {
            public string Name, Group, Text, Default, Current;
            internal readonly List<KeyCode> keys = new List<KeyCode>();
            internal readonly List<GamepadButton> buttons = new List<GamepadButton>();
            internal bool before, now;
            internal PointerEventData press; // the on-screen button it is holding
            internal bool used;             // it already did something in this frame
        }

        // Two actions of the same group can't share a key; of different groups, they can.
        static readonly KeyAction[] all =
        {
            new KeyAction { Name = "up", Group = "move", Text = "Move up / forward", Default = "W,UpArrow,PadDpadUp" },
            new KeyAction { Name = "down", Group = "move", Text = "Move down / back", Default = "S,DownArrow,PadDpadDown" },
            new KeyAction { Name = "left", Group = "move", Text = "Move left", Default = "A,LeftArrow,PadDpadLeft" },
            new KeyAction { Name = "right", Group = "move", Text = "Move right", Default = "D,RightArrow,PadDpadRight" },
            new KeyAction { Name = "action1", Group = "battle", Text = "Airstrike, sub boost, interact, button 1", Default = "J,PadX" },
            new KeyAction { Name = "action2", Group = "battle", Text = "Torpedoes, button 2", Default = "K,PadA" },
            new KeyAction { Name = "action3", Group = "battle", Text = "Main guns, sub dive, button 3", Default = "L,PadB" },
            new KeyAction { Name = "action4", Group = "battle", Text = "Call submarines, button 4", Default = "H,PadY" },
            new KeyAction { Name = "pause", Group = "battle", Text = "Pause", Default = "BackQuote,PadStart" },
            new KeyAction { Name = "auto", Group = "battle", Text = "Auto battle", Default = "Z,PadSelect" },
            new KeyAction { Name = "speed", Group = "battle", Text = "Battle speed", Default = "X,PadRightShoulder" },
            new KeyAction { Name = "jump", Group = "walk", Text = "Jump (island, minigames)", Default = "Space,PadA" },
            new KeyAction { Name = "run", Group = "walk", Text = "Run (island)", Default = "LeftShift,PadLeftShoulder" },
            new KeyAction { Name = "confirm", Group = "general", Text = "Confirm, next line", Default = "Return,Space,PadA" },
            new KeyAction { Name = "back", Group = "general", Text = "Back", Default = "Escape,PadB" },
            new KeyAction { Name = "click", Group = "general", Text = "Click (right stick moves the pointer)", Default = "PadRightTrigger" },
            new KeyAction { Name = "screenshot", Group = "general", Text = "Save a screenshot", Default = "F12" },
        };

        static readonly Dictionary<string, KeyAction> byName = new Dictionary<string, KeyAction>();
        static readonly KeyCode[] anyKey = (KeyCode[])Enum.GetValues(typeof(KeyCode));
        static readonly List<RaycastResult> hits = new List<RaycastResult>();
        static int frame = -1;
        static bool wasTyping, free; // free: the keys are for the game
        static Gamepad pad;
        static float awakeUntil;
        static LuaFunction listener;

        /// <summary>The Lua already handles the keys: until then, GameMain does Back.</summary>
        internal static bool LuaReady;

        static string FilePath { get { return Path.Combine(Startup.Folder, "user/keys.txt"); } }

        static Keys()
        {
            foreach (var a in all) byName[a.Name] = a;
            XInputGamepad.Register();
            try { Load(); }
            catch (Exception e) { Debug.LogError("[native] keys.txt: " + e.Message); }
        }

        // ---- the keys of each action

        public static void Load()
        {
            foreach (var a in all) Assign(a, a.Default);
            if (!File.Exists(FilePath)) { Save(); return; }
            foreach (var line in File.ReadAllLines(FilePath))
            {
                var r = line.Trim();
                int i = r.IndexOf('=');
                if (r.StartsWith("#") || i < 0) continue;
                KeyAction a;
                if (byName.TryGetValue(r.Substring(0, i).Trim(), out a)) Assign(a, r.Substring(i + 1));
                else Debug.LogWarning("[native] keys.txt: no such action: " + r);
            }
        }

        static void Assign(KeyAction a, string keys)
        {
            a.keys.Clear(); a.buttons.Clear();
            var ok = new List<string>();
            foreach (var part in keys.Split(','))
            {
                var t = part.Trim(); KeyCode k; GamepadButton b;
                if (t.Length == 0) continue;
                if (t.StartsWith("Pad") && Enum.TryParse(t.Substring(3), out b)) { a.buttons.Add(b); t = PadName(b); }
                else if (Enum.TryParse(t, out k)) a.keys.Add(k);
                else { Debug.LogWarning("[native] keys.txt: unknown key: " + t); continue; }
                ok.Add(t);
            }
            a.Current = string.Join(",", ok);
        }

        /// <summary>The same button has several names (East, B, Circle): here, always the one the default keys use.</summary>
        static string PadName(GamepadButton b) { return "Pad" + (b == GamepadButton.A ? "A" : b == GamepadButton.B ? "B" : b == GamepadButton.X ? "X" : b == GamepadButton.Y ? "Y" : b.ToString()); }

        static void Save()
        {
            var s = new StringBuilder("# The game's keys. One line per action: action=Key,Key (empty: none).\n# The names are Unity's (A, Alpha1, Space, UpArrow, Mouse3) and, for a gamepad, Pad and the button (PadA, PadStart).\n");
            foreach (var a in all) s.Append(a.Name).Append('=').Append(a.Current).Append('\n');
            Directory.CreateDirectory(Path.GetDirectoryName(FilePath));
            File.WriteAllText(FilePath, s.ToString());
        }

        // ---- the state of this frame

        /// <summary>Once per frame, from GameMain.Update or from the Lua, whichever runs first.</summary>
        public static void EachFrame()
        {
            if (frame == Time.frameCount) return;
            frame = Time.frameCount;
            // the field handles the key in this same frame, before or after: the Enter that ends the typing confirms
            // nothing else
            bool typing = Pointer.Typing;
            free = Application.isFocused && !typing && !wasTyping && listener == null;
            Submitted = wasTyping && (Input.GetKeyDown(KeyCode.Return) || Input.GetKeyDown(KeyCode.KeypadEnter));
            wasTyping = typing;
            if (listener != null) Listen();
            bool modifier = Input.GetKey(KeyCode.LeftControl) || Input.GetKey(KeyCode.RightControl) || Input.GetKey(KeyCode.LeftAlt) || Input.GetKey(KeyCode.RightAlt);
            pad = FindPad();
            foreach (var a in all)
            {
                a.before = a.now; a.now = a.used = false;
                if (free)
                {
                    // it starts with the press: a key that was already held doesn't count
                    foreach (var k in a.keys) a.now |= a.before ? Input.GetKey(k) : Input.GetKeyDown(k) && !modifier;
                    if (pad != null) foreach (var b in a.buttons) a.now |= a.before ? pad[b].isPressed : pad[b].wasPressedThisFrame;
                }
                if (a.press != null && !a.now) Release(a, free);
            }
            // a gamepad's right stick moves the pointer: that way everything can be reached
            var v = pad == null || !free ? Vector2.zero : pad.rightStick.ReadValue();
            // to Windows, playing with a gamepad isn't using the PC: it turns the screen off
            if (pad != null && free && Time.unscaledTime > awakeUntil && (v != Vector2.zero || pad.leftStick.ReadValue() != Vector2.zero || Array.Exists(all, a => a.now)))
            { Win32Window.InUse(); awakeUntil = Time.unscaledTime + 20; }
            if (v != Vector2.zero && Mouse.current != null) Mouse.current.WarpCursorPosition((Vector2)Input.mousePosition + v * v.magnitude * Screen.height * 1.2f * Time.unscaledDeltaTime);
        }

        /// <summary>In this frame, Enter ended the typing in a field.</summary>
        public static bool Submitted { get; private set; }

        /// <summary>A gamepad's click, as the last frame left it (Pointer asks, and it can't come back in here).</summary>
        internal static bool Click { get { return byName["click"].now; } }

        /// <summary>The first real gamepad: the island's on-screen stick passes itself off as another one.</summary>
        static Gamepad FindPad()
        {
            var pads = Gamepad.all;
            for (int i = 0; i < pads.Count; i++) if (pads[i].usages.Count == 0) return pads[i];
            return null;
        }

        public static bool Held(string action) { EachFrame(); return byName[action].now; }
        public static bool Pressed(string action) { EachFrame(); var a = byName[action]; return a.now && !a.before; }
        public static bool Released(string action) { EachFrame(); var a = byName[action]; return !a.now && a.before; }

        /// <summary>
        /// A key with two actions (Space jumps and confirms; a gamepad's A fires torpedoes and confirms) does only
        /// one: the one declared used takes the press away from the others.
        /// </summary>
        public static bool Used(string action) { return byName[action].used; }

        static void Use(KeyAction a)
        {
            foreach (var other in all)
                if (other != a && (other.keys.Exists(k => a.keys.Contains(k) && Input.GetKeyDown(k)) || pad != null && other.buttons.Exists(b => a.buttons.Contains(b) && pad[b].wasPressedThisFrame))) other.used = true;
        }

        /// <summary>Which way to go: length 1 with keys, diagonals too; with a gamepad's stick, as far as it is tilted.</summary>
        public static Vector2 Direction(bool withStick = true)
        {
            EachFrame();
            var v = new Vector2((byName["right"].now ? 1 : 0) - (byName["left"].now ? 1 : 0), (byName["up"].now ? 1 : 0) - (byName["down"].now ? 1 : 0));
            if (v == Vector2.zero && withStick && pad != null && free) return pad.leftStick.ReadValue();
            return v.normalized;
        }

        // ---- an on-screen button, pressed by a key

        /// <summary>
        /// Holds that button as long as the key is held, like a finger on it. If it isn't visible, or something
        /// covers it, nothing happens: a key never presses anything else.
        /// </summary>
        public static bool Press(string action, GameObject button)
        {
            var es = EventSystem.current;
            if (es == null || button == null || !button.activeInHierarchy) return false;
            var r = button.transform as RectTransform;
            var canvas = button.GetComponentInParent<Canvas>();
            if (r == null || canvas == null) return false;
            var camera = canvas.rootCanvas.renderMode == RenderMode.ScreenSpaceOverlay ? null : canvas.rootCanvas.worldCamera;
            var ev = TouchAt(es, RectTransformUtility.WorldToScreenPoint(camera, r.TransformPoint(r.rect.center)));
            if (ev == null) return false;
            var top = ev.rawPointerPress;
            if (!top.transform.IsChildOf(button.transform) && ev.pointerClick != button && ExecuteEvents.GetEventHandler<IPointerDownHandler>(top) != button) return false;
            Use(byName[action]);
            PressDown(byName[action], ev);
            return true;
        }

        /// <summary>
        /// "Tap anywhere": the reward screens, the endings and the stories go on with a tap on the background. This
        /// looks for a point where the topmost thing is a button that fills the whole window; if there is none,
        /// nothing is touched.
        /// </summary>
        public static bool TapBackground(string action)
        {
            var es = EventSystem.current;
            if (es == null) return false;
            foreach (var p in background)
            {
                var ev = TouchAt(es, new Vector2(p.x * Screen.width, p.y * Screen.height));
                if (ev == null || ev.pointerClick == null) continue;
                var r = ev.pointerClick.transform as RectTransform;
                var canvas = r == null ? null : r.GetComponentInParent<Canvas>();
                if (canvas == null) continue;
                r.GetWorldCorners(corners);
                var camera = canvas.rootCanvas.renderMode == RenderMode.ScreenSpaceOverlay ? null : canvas.rootCanvas.worldCamera;
                var a = RectTransformUtility.WorldToScreenPoint(camera, corners[0]); var b = RectTransformUtility.WorldToScreenPoint(camera, corners[2]);
                if (a.x > 1 || a.y > 1 || b.x < Screen.width - 1 || b.y < Screen.height - 1) continue;
                // if it is a window's background, touching it closes the window: its accept button goes instead, and
                // if it has a cancel button and no accept button we know, nothing
                bool asks = false;
                foreach (var c in r.parent.GetComponentsInChildren<Button>())
                {
                    if (accept.IsMatch(c.name) && c.interactable && Press(action, c.gameObject)) return true;
                    asks |= cancel.IsMatch(c.name);
                }
                if (asks) return false;
                PressDown(byName[action], ev);
                return true;
            }
            return false;
        }

        static readonly Regex accept = new Regex("confirm|sure|queren|queding|^(btn_?)?ok(_?btn)?$", RegexOptions.IgnoreCase), cancel = new Regex("cancel|quxiao", RegexOptions.IgnoreCase);
        static readonly Vector2[] background = { new Vector2(0.5f, 0.5f), new Vector2(0.02f, 0.5f), new Vector2(0.98f, 0.5f), new Vector2(0.5f, 0.02f), new Vector2(0.5f, 0.98f) };
        static readonly Vector3[] corners = new Vector3[4];

        static PointerEventData TouchAt(EventSystem es, Vector2 p)
        {
            var ev = new PointerEventData(es) { position = p, pressPosition = p, button = PointerEventData.InputButton.Left, clickCount = 1, clickTime = Time.unscaledTime, eligibleForClick = true, pointerId = 100 };
            hits.Clear();
            es.RaycastAll(ev, hits);
            if (hits.Count == 0) return null;
            ev.pointerCurrentRaycast = ev.pointerPressRaycast = hits[0];
            ev.rawPointerPress = ev.pointerEnter = hits[0].gameObject;
            ev.pointerClick = ExecuteEvents.GetEventHandler<IPointerClickHandler>(ev.rawPointerPress);
            return ev;
        }

        static void PressDown(KeyAction a, PointerEventData ev)
        {
            if (a.press != null) Release(a, false);
            ev.pointerPress = ExecuteEvents.ExecuteHierarchy(ev.rawPointerPress, ev, ExecuteEvents.pointerDownHandler) ?? ev.pointerClick;
            a.press = ev;
            // an ordinary button does its thing on release: with a key there is no reason to wait
            if (ev.pointerClick != null && ev.pointerClick.GetComponent<Selectable>() != null && ev.pointerClick.GetComponent<EventTriggerListener>() == null) Release(a, true);
        }

        static void Release(KeyAction a, bool ok)
        {
            var ev = a.press; a.press = null;
            if (!ok && ev.pointerPress != null) ExecuteEvents.Execute(ev.pointerPress, ev, ExecuteEvents.pointerExitHandler); // cancel, don't fire
            if (ev.pointerPress != null) ExecuteEvents.Execute(ev.pointerPress, ev, ExecuteEvents.pointerUpHandler);
            if (ok && ev.pointerClick != null) ExecuteEvents.Execute(ev.pointerClick, ev, ExecuteEvents.pointerClickHandler);
            if (ok && ev.pointerPress != null) ExecuteEvents.Execute(ev.pointerPress, ev, ExecuteEvents.pointerExitHandler);
        }

        // ---- for the settings page

        /// <summary>The next key pressed goes to that function, by name; Escape sends "".</summary>
        static void Listen()
        {
            string which = null;
            if (Input.GetKeyDown(KeyCode.Escape)) which = "";
            else if (Input.anyKeyDown)
            {
                foreach (var k in anyKey)
                    if (k != KeyCode.None && k != KeyCode.Mouse0 && k < KeyCode.JoystickButton0 && Input.GetKeyDown(k)) { which = k.ToString(); break; }
            }
            // apart: a real gamepad's button also counts as a key for anyKeyDown
            if (which == null && pad != null)
                foreach (GamepadButton b in Enum.GetValues(typeof(GamepadButton)))
                    if (pad[b].wasPressedThisFrame) { which = PadName(b); break; }
            if (which == null) return;
            var f = listener; listener = null;
            f.Call(which);
            f.Dispose();
        }

        // ---- the same, for the Lua: NativeKeys.Pressed("action1")

        internal static readonly Dictionary<string, LuaCSFunction> ForLua = new Dictionary<string, LuaCSFunction>
        {
            // x, y, and the actions pressed in this frame ("action1 jump"), or nil
            { "EachFrame", L => { LuaReady = true; EachFrame(); var v = Direction(); LuaDLL.lua_pushnumber(L, v.x); LuaDLL.lua_pushnumber(L, v.y); string b = null; foreach (var a in all) if (a.now && !a.before) b = b == null ? a.Name : b + " " + a.Name; LuaDLL.lua_pushstring(L, b); return 3; } },
            { "Walk", L => { Walk.EachFrame(LuaDLL.lua_toboolean(L, 1) ? Direction() : Vector2.zero); return 0; } },
            { "Walking", L => { LuaDLL.lua_pushboolean(L, Island.Walking); return 1; } },
            { "Submitted", L => { LuaDLL.lua_pushboolean(L, Submitted); return 1; } },
            { "Back", L => { Phone.Back(); return 0; } },
            { "Held", L => { LuaDLL.lua_pushboolean(L, Held(ToLua.CheckString(L, 1))); return 1; } },
            { "Pressed", L => { LuaDLL.lua_pushboolean(L, Pressed(ToLua.CheckString(L, 1))); return 1; } },
            { "Use", L => { Use(byName[ToLua.CheckString(L, 1)]); return 0; } },
            { "Used", L => { LuaDLL.lua_pushboolean(L, Used(ToLua.CheckString(L, 1))); return 1; } },
            { "Released", L => { LuaDLL.lua_pushboolean(L, Released(ToLua.CheckString(L, 1))); return 1; } },
            { "Press", L => { LuaDLL.lua_pushboolean(L, Press(ToLua.CheckString(L, 1), (GameObject)ToLua.ToObject(L, 2))); return 1; } },
            { "TapBackground", L => { LuaDLL.lua_pushboolean(L, TapBackground(ToLua.CheckString(L, 1))); return 1; } },
            // lines of "name|group|text|keys|default keys"
            { "List", L => { var s = new StringBuilder(); foreach (var a in all) s.Append(a.Name).Append('|').Append(a.Group).Append('|').Append(a.Text).Append('|').Append(a.Current).Append('|').Append(a.Default).Append('\n'); LuaDLL.lua_pushstring(L, s.ToString()); return 1; } },
            // Assign(action, "J,PadX"): saves and returns the action of the same group that lost that key, or nil
            { "Assign", L => { LuaDLL.lua_pushstring(L, Change(byName[ToLua.CheckString(L, 1)], ToLua.CheckString(L, 2))); return 1; } },
            { "Restore", L => { foreach (var a in all) Assign(a, a.Default); Save(); return 0; } },
            { "Listen", L => { listener = ToLua.CheckLuaFunction(L, 1); return 0; } },
            { "StopListening", L => { listener = null; return 0; } },
        };

        static string Change(KeyAction a, string keys)
        {
            Assign(a, keys);
            string lost = null;
            foreach (var other in all)
            {
                if (other == a || other.Group != a.Group) continue;
                var left = new List<string>(other.Current.Split(','));
                if (left.RemoveAll(t => t.Length > 0 && Array.IndexOf(a.Current.Split(','), t) >= 0) == 0) continue;
                Assign(other, string.Join(",", left)); lost = other.Name;
            }
            Save();
            return lost;
        }
    }
}
