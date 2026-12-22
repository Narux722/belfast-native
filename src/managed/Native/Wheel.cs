using System.Collections.Generic;
using System.Reflection;
using UnityEngine;
using UnityEngine.EventSystems;
using UnityEngine.UI;

namespace Native
{
    /// <summary>
    /// The mouse wheel: it scrolls the list under the pointer and, if there is none (or with Ctrl), zooms whatever is
    /// pinched on a phone. Whoever zooms is spoken to directly, without pretending there are fingers: two fake
    /// fingers press whatever they have under them. On the island the game already uses it.
    /// </summary>
    public static class Wheel
    {
        const float Step = 110f;        // how far a list scrolls per notch, in interface units
        const float Pinch = 90f;     // how far the fingers open per notch, in points

        static readonly List<RaycastResult> hits = new List<RaycastResult>();

        public static void EachFrame()
        {
            float d = Input.mouseScrollDelta.y;
            if (d == 0 || !Application.isFocused || EventSystem.current == null) return;
            bool ctrl = Input.GetKey(KeyCode.LeftControl) || Input.GetKey(KeyCode.RightControl);
            var ev = new PointerEventData(EventSystem.current) { position = Input.mousePosition, scrollDelta = new Vector2(0, d) };
            hits.Clear();
            EventSystem.current.RaycastAll(ev, hits);
            if (ctrl || hits.Count == 0 || !Scroll(hits[0].gameObject.transform, ev)) ZoomBy(d * Pinch);
        }

        static bool Scroll(Transform t, PointerEventData ev)
        {
            for (; t != null; t = t.parent)
            {
                var s = t.GetComponent<ScrollRect>();
                if (s != null && s.isActiveAndEnabled && s.content != null && s.content.GetComponent<Zoom>() == null && Overflows(s.content, s.viewport != null ? s.viewport : (RectTransform)t, s.horizontal, s.vertical))
                { s.scrollSensitivity = Step; s.OnScroll(ev); return true; }
                var l = t.GetComponent<LScrollRect>();
                if (l != null && l.isActiveAndEnabled) { l.scrollSensitivity = Step; l.OnScroll(ev); return true; }
            }
            return false;
        }

        static bool Overflows(RectTransform content, RectTransform frame, bool h, bool v)
        {
            return h && content.rect.width > frame.rect.width + 1 || v && content.rect.height > frame.rect.height + 1;
        }

        static readonly BindingFlags inner = BindingFlags.Instance | BindingFlags.NonPublic;
        static readonly MethodInfo pinch = typeof(PinchZoom).GetMethod("ZoomFunc", inner), zoom = typeof(Zoom).GetMethod("SetScale", inner),
            beginPinch = typeof(GlobalClickEventMgr).GetMethod("OnBeginPinch", inner), movePinch = typeof(GlobalClickEventMgr).GetMethod("OnPinch", inner), endPinch = typeof(GlobalClickEventMgr).GetMethod("OnEndPinch", inner);
        static readonly FieldInfo multiTarget = typeof(MultiTouchZoom).GetField("_tf", inner);

        static void ZoomBy(float d)
        {
            var g = GlobalClickEventMgr.Inst;
            if (g != null) // the room
            {
                var p = (Vector2)Input.mousePosition; var m = new Vector2(Screen.height * 0.2f, 0); var c = new Vector2(d / 2, 0);
                beginPinch.Invoke(g, new object[] { p - m, p + m });
                movePinch.Invoke(g, new object[] { p - m - c, p + m + c });
                endPinch.Invoke(g, null);
            }
            foreach (var z in Object.FindObjectsOfType<PinchZoom>()) if (z.enabled) pinch.Invoke(z, new object[] { d });
            // the coloring book keeps it disabled until there are two fingers
            foreach (var z in Object.FindObjectsOfType<Zoom>()) zoom.Invoke(z, new object[] { d });
            foreach (var z in Object.FindObjectsOfType<MultiTouchZoom>())
            {
                var t = multiTarget.GetValue(z) as Transform;
                if (t == null || !z.enabled) continue;
                float e = Mathf.Clamp(t.localScale.x + d * z.zoomSpeed, z.minZoom, z.maxZoom);
                t.localScale = new Vector3(e, e, t.localScale.z);
            }
        }

        /// <summary>The EventSystem doesn't hand it out: a button with any listener kept it and the list didn't move.</summary>
        [Patch("UnityEngine.UI", "UnityEngine.EventSystems.BaseInput", "get_mouseScrollDelta", 0)]
        public static Vector2 Silent(BaseInput b) { return Vector2.zero; }
    }
}
