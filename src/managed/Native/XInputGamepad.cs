using System.Runtime.InteropServices;
using UnityEngine.InputSystem;
using UnityEngine.InputSystem.Layouts;
using UnityEngine.InputSystem.LowLevel;
using UnityEngine.InputSystem.Utilities;
using UnityEngine.InputSystem.XInput;

namespace Native
{
    /// <summary>
    /// An Xbox gamepad (or one Windows presents as such). The game's Input System is compiled for Android and doesn't
    /// bring the Windows one: the engine announced an "XInput" gamepad, nobody recognized it and no button worked.
    /// The place of each value is that of XInputControllerWindows, in Unity's public code.
    /// </summary>
    [InputControlLayout(stateType = typeof(State))]
    public class XInputGamepad : XInputController
    {
        internal static void Register()
        {
            InputSystem.RegisterLayout<XInputGamepad>("XInputControllerWindows", new InputDeviceMatcher().WithInterface("XInput"));
        }

        [StructLayout(LayoutKind.Explicit, Size = 12)]
        internal struct State : IInputStateTypeInfo
        {
            public FourCC format { get { return new FourCC('X', 'I', 'N', 'P'); } }

            [InputControl(name = "dpad", layout = "Dpad", sizeInBits = 4, bit = 0)]
            [InputControl(name = "dpad/up", bit = 0)]
            [InputControl(name = "dpad/down", bit = 1)]
            [InputControl(name = "dpad/left", bit = 2)]
            [InputControl(name = "dpad/right", bit = 3)]
            [InputControl(name = "start", bit = 4)]
            [InputControl(name = "select", bit = 5)]
            [InputControl(name = "leftStickPress", bit = 6)]
            [InputControl(name = "rightStickPress", bit = 7)]
            [InputControl(name = "leftShoulder", bit = 8)]
            [InputControl(name = "rightShoulder", bit = 9)]
            [InputControl(name = "buttonSouth", bit = 12)]
            [InputControl(name = "buttonEast", bit = 13)]
            [InputControl(name = "buttonWest", bit = 14)]
            [InputControl(name = "buttonNorth", bit = 15)]
            [FieldOffset(0)] public ushort buttons;

            [InputControl(name = "leftTrigger", format = "BYTE")]
            [FieldOffset(2)] public byte leftTrigger;

            [InputControl(name = "rightTrigger", format = "BYTE")]
            [FieldOffset(3)] public byte rightTrigger;

            [InputControl(name = "leftStick", layout = "Stick", format = "VC2S")]
            [InputControl(name = "leftStick/x", offset = 0, format = "SHRT", parameters = "clamp=false,invert=false,normalize=false")]
            [InputControl(name = "leftStick/left", offset = 0, format = "SHRT")]
            [InputControl(name = "leftStick/right", offset = 0, format = "SHRT")]
            [InputControl(name = "leftStick/y", offset = 2, format = "SHRT", parameters = "clamp=false,invert=false,normalize=false")]
            [InputControl(name = "leftStick/up", offset = 2, format = "SHRT")]
            [InputControl(name = "leftStick/down", offset = 2, format = "SHRT")]
            [FieldOffset(4)] public short leftX;
            [FieldOffset(6)] public short leftY;

            [InputControl(name = "rightStick", layout = "Stick", format = "VC2S")]
            [InputControl(name = "rightStick/x", offset = 0, format = "SHRT", parameters = "clamp=false,invert=false,normalize=false")]
            [InputControl(name = "rightStick/left", offset = 0, format = "SHRT")]
            [InputControl(name = "rightStick/right", offset = 0, format = "SHRT")]
            [InputControl(name = "rightStick/y", offset = 2, format = "SHRT", parameters = "clamp=false,invert=false,normalize=false")]
            [InputControl(name = "rightStick/up", offset = 2, format = "SHRT")]
            [InputControl(name = "rightStick/down", offset = 2, format = "SHRT")]
            [FieldOffset(8)] public short rightX;
            [FieldOffset(10)] public short rightY;
        }
    }
}
