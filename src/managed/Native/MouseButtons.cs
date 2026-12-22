using System;
using System.Reflection;
using UnityEngine;
using TouchPhase = UnityEngine.TouchPhase;

namespace Native
{
    /// <summary>
    /// A gamepad's trigger is a finger and, as on Android, the first finger is also the left mouse button. The
    /// engine's own functions are replaced, so the real buttons are asked for as keys.
    /// </summary>
    public static class MouseButtons
    {
        delegate bool Query(KeyCode k);

        static T Engine<T>(string name) where T : class
        {
            return Delegate.CreateDelegate(typeof(T), typeof(Input).GetMethod(name, BindingFlags.Static | BindingFlags.NonPublic)) as T;
        }

        static readonly Query isHeld = Engine<Query>("GetKeyInt"), wentDown = Engine<Query>("GetKeyDownInt"), wentUp = Engine<Query>("GetKeyUpInt");

        [Patch("UnityEngine.InputLegacyModule", "UnityEngine.Input", "GetMouseButton", 1)]
        public static bool Held(int b) { var f = b == 0 ? Pointer.PadPhase() : null; return f != null ? f != TouchPhase.Ended : isHeld(KeyCode.Mouse0 + b); }

        [Patch("UnityEngine.InputLegacyModule", "UnityEngine.Input", "GetMouseButtonDown", 1)]
        public static bool Down(int b) { var f = b == 0 ? Pointer.PadPhase() : null; return f != null ? f == TouchPhase.Began : wentDown(KeyCode.Mouse0 + b); }

        [Patch("UnityEngine.InputLegacyModule", "UnityEngine.Input", "GetMouseButtonUp", 1)]
        public static bool Up(int b) { var f = b == 0 ? Pointer.PadPhase() : null; return f != null ? f == TouchPhase.Ended : wentUp(KeyCode.Mouse0 + b); }
    }
}
