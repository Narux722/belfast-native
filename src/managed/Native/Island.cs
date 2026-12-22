using System.Reflection;
using UnityEngine;
using UnityEngine.InputSystem;

namespace Native
{
    /// <summary>
    /// The island already has a keyboard (W A S D, space and shift), with fixed keys and without checking whether
    /// someone is typing in the chat. The PC's keyboard is turned off for that system (Input System, which nothing
    /// else uses) and those keys go through Keys, as in the rest of the game. The on-screen stick and buttons, and a
    /// gamepad's stick, are still its own.
    /// </summary>
    public static class Island
    {
        static readonly FieldInfo inputs = typeof(InputController).GetField("common", BindingFlags.Instance | BindingFlags.NonPublic);
        static InputController controller;
        static CommonInput input;
        static IslandBaseActionMap mover;
        static Vector2 heading;

        [Patch("azurlane.island", "InputController", "EnableInput", 0)]
        public static void Enable(InputController c)
        {
            controller = c; input = (CommonInput)inputs.GetValue(c); heading = Vector2.zero;
            foreach (var d in InputSystem.devices) if (d is Keyboard && d.native) InputSystem.DisableDevice(d);
            input.Enable();
        }

        /// <summary>Someone is walking on the island (nothing has taken control away from the player).</summary>
        public static bool Walking { get { return controller != null && input.Player.Move.enabled; } }

        public static void EachFrame()
        {
            if (controller == null) return;
            var onFoot = controller.GetPlayerActionMap<PlayerActionMap>();
            // walking, or placing furniture; if the game took control (a dialogue), it stops
            var map = input.Player.Move.enabled ? onFoot : input.Agora.Move.enabled ? (IslandBaseActionMap)controller.GetPlayerActionMap<AgoraActionMap>() : null;
            var v = map == null ? Vector2.zero : Keys.Direction(false);
            if (v != heading)
            {
                if (v != Vector2.zero) { mover = map; if (map.UpdateMove != null) map.UpdateMove(v); }
                else if (mover.CancelMove != null) mover.CancelMove();
                heading = v;
            }
            if (input.Player.Jump.enabled && Keys.Pressed("jump") && onFoot.UpdateJump != null) onFoot.UpdateJump();
            if (Keys.Released("jump") && onFoot.CancelJump != null) onFoot.CancelJump();
            if (input.Player.Sprint.enabled && Keys.Pressed("run") && onFoot.UpdateSprint != null) onFoot.UpdateSprint();
            if (Keys.Released("run") && onFoot.CancelSprint != null) onFoot.CancelSprint();
        }
    }
}
