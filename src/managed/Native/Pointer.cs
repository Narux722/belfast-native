using System.Collections.Generic;
using System.Reflection;
using UnityEngine;
using UnityEngine.EventSystems;
using UnityEngine.UI;

namespace Native
{
    /// <summary>
    /// The mouse as a finger. The game is made to be touched: the battle's stick, the main screen's idle mode, the
    /// photos and several minigames read Input.touches, and the EventSystem hands the touches to the buttons.
    ///   0 the left button;
    ///   1 the right or the middle one: it drags (the map, the 3D camera, a list) and never clicks.
    /// The wheel isn't made of fingers (Wheel.cs) and neither is the keyboard (Keys.cs): pressing two keys can't be
    /// mistaken for pinching the screen.
    /// </summary>
    public static class Pointer
    {
        static readonly Finger mouse = new Finger(0), drag = new Finger(1);
        static readonly Touch[] touches = new Touch[2];
        static int count, frame = -1;
        static bool wasClick, fromPad;

        /// <summary>
        /// A finger goes down, moves and lifts, each in its own frame. A click that fits whole in one frame (while
        /// something loads) also comes out in two; if the window loses the focus it is cancelled. It stays still
        /// until it really moves, as on a touch screen: some buttons do nothing if one single point changes between
        /// press and release (LongPressTrigger: the island's clothes and furniture), and a hand on a mouse almost
        /// always moves it. Four points is what Windows forgives a click, and less than the five at which the game
        /// starts a drag (EventSystem), so no drag notices. Past them the finger goes to where the hand is: nothing
        /// of the way is lost.
        /// </summary>
        class Finger
        {
            const float Slop = 4;
            readonly int id;
            bool down, pending, quick, moved;
            Vector2 last, start;
            public bool Down { get { return down; } }

            public Finger(int id) { this.id = id; }

            /// <summary>With noClick it is cancelled when it lifts: what was under it never hears of a tap.</summary>
            public void Follow(bool press, bool held, Vector2 p, bool noClick = false)
            {
                pending |= press;
                if (!down)
                {
                    if (!pending) return;
                    pending = moved = false; down = true; quick = !held; last = start = p;
                    Put(p, Vector2.zero, TouchPhase.Began);
                    return;
                }
                moved |= !quick && (p - start).magnitude > Slop;
                if (!moved) p = start;
                var phase = !Application.isFocused || noClick && !held ? TouchPhase.Canceled : !held || pending ? TouchPhase.Ended : p == last ? TouchPhase.Stationary : TouchPhase.Moved;
                down = phase == TouchPhase.Moved || phase == TouchPhase.Stationary;
                Put(p, p - last, phase);
                last = p;
            }

            void Put(Vector2 p, Vector2 delta, TouchPhase phase)
            {
                touches[count++] = new Touch
                {
                    fingerId = id, position = p, rawPosition = p, deltaPosition = delta, deltaTime = Time.unscaledDeltaTime, tapCount = 1,
                    phase = phase, type = TouchType.Direct, pressure = 1, maximumPossiblePressure = 1, radius = 10
                };
            }
        }

        static void Refresh()
        {
            if (frame == Time.frameCount) return;
            frame = Time.frameCount; count = 0;
            bool wasFromPad = fromPad;
            fromPad = false; // the questions below about the mouse button go through PadPhase
            Vector2 p = Input.mousePosition;
            bool click = Keys.Click;
            mouse.Follow((Input.GetMouseButtonDown(0) || click && !wasClick) && !drag.Down, Input.GetMouseButton(0) || click, p); // one at a time: two fingers is a pinch
            wasClick = click; fromPad = count > 0 && (click || wasFromPad);
            bool press = Input.GetMouseButtonDown(1) || Input.GetMouseButtonDown(2);
            drag.Follow(press && !Input.GetMouseButton(0) && CanDrag(p), Input.GetMouseButton(1) || Input.GetMouseButton(2), p, true);
        }

        static readonly List<RaycastResult> hits = new List<RaycastResult>();
        static readonly FieldInfo onDrag = typeof(EventTriggerListener).GetField("onDrag", BindingFlags.Instance | BindingFlags.NonPublic);

        /// <summary>What is under the pointer can be dragged. A button that is only pressed (the battle's) can't.</summary>
        static bool CanDrag(Vector2 p)
        {
            var es = EventSystem.current;
            if (es == null) return false;
            hits.Clear();
            es.RaycastAll(new PointerEventData(es) { position = p }, hits);
            var o = hits.Count == 0 ? null : ExecuteEvents.GetEventHandler<IDragHandler>(hits[0].gameObject);
            if (o == null) return false;
            var e = o.GetComponent<EventTriggerListener>();
            return e == null || onDrag.GetValue(e) != null;
        }

        /// <summary>A text field is taking the keys.</summary>
        public static bool Typing
        {
            get
            {
                var o = EventSystem.current == null ? null : EventSystem.current.currentSelectedGameObject;
                var box = o == null ? null : o.GetComponent<InputField>();
                return box != null && box.isFocused;
            }
        }

        /// <summary>This frame's phase of the finger that isn't the mouse button but a gamepad's trigger, if there is one.</summary>
        internal static TouchPhase? PadPhase()
        {
            Refresh();
            return !fromPad ? (TouchPhase?)null : touches[0].phase == TouchPhase.Canceled ? TouchPhase.Ended : touches[0].phase;
        }

        [Patch("UnityEngine.InputLegacyModule", "UnityEngine.Input", "get_touchCount", 0)]
        public static int Count() { Refresh(); return count; }

        [Patch("UnityEngine.InputLegacyModule", "UnityEngine.Input", "GetTouch", 1)]
        public static Touch Get(int i) { Refresh(); return i < count ? touches[i] : default(Touch); }

        [Patch("UnityEngine.InputLegacyModule", "UnityEngine.Input", "get_touchSupported", 0)]
        public static bool HasTouch() { return true; }

        /// <summary>Without this, going to another window leaves the buttons pressed: they never hear that the finger is gone.</summary>
        [Patch("UnityEngine.UI", "UnityEngine.EventSystems.StandaloneInputModule", "ShouldIgnoreEventsOnNoFocus", 0)]
        public static bool KeepEvents(StandaloneInputModule m) { return false; }
    }
}
