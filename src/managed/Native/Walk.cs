using System.Collections.Generic;
using UnityEngine;
using UnityEngine.EventSystems;

namespace Native
{
    /// <summary>
    /// The movement keys where the game expects a finger to drag: walking around a 3D room (or moving its photo
    /// camera) and scrolling the campaign map. Whoever receives the drag is spoken to directly, with the exact
    /// direction: there is no touch.
    /// </summary>
    public static class Walk
    {
        const float FullSpeed = 200f; // dorm3droomtemplatescene.lua: at 200 points it walks at full speed
        const float MapSpeed = 1100f;

        static SlideController room;
        static EventTriggerListener map;
        static Vector2 heading;

        /// <summary>Once per frame, if there is no stick to move (lua/09-keyboard.lua).</summary>
        public static void EachFrame(Vector2 v)
        {
            if (v == Vector2.zero && heading == Vector2.zero) return;
            var ev = new PointerEventData(EventSystem.current) { position = Vector2.zero };
            if (heading == Vector2.zero) Begin(ev);
            if (room != null)
            {
                if (v == Vector2.zero || !room.isActiveAndEnabled) { room.OnEndDrag(ev); room = null; }
                else if (v != heading) { ev.delta = (v - heading) * FullSpeed; room.OnDrag(ev); }
            }
            else if (map != null && map.isActiveAndEnabled)
            {
                ev.delta = -v * MapSpeed * Time.unscaledDeltaTime * Screen.height / 720;
                map.OnDrag(ev);
            }
            heading = v;
        }

        static void Begin(PointerEventData ev)
        {
            map = null;
            foreach (var s in Object.FindObjectsOfType<SlideController>()) if (s.name == "Move") { room = s; s.OnBeginDrag(ev); return; }
            var o = GameObject.Find("DragLayer");
            if (o != null) map = o.GetComponent<EventTriggerListener>();
        }
    }
}
