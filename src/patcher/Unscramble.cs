// patcher --unscramble <the game's azurlane.references.dll> <scrambled bundle> <output>: the bundle with the game's Lua
// comes scrambled, and the converter only reads ordinary Unity bundles. The game's own function opens it, run from the
// copy of the game this PC has: nothing of how it works is written here. Inside the game, Native.dll accepts the bundle
// already open, so nobody has to scramble it again. The DLL has to be the original one, not the patched one in game\.
using System.Reflection;

static class Unscramble
{
    public static int Run(string dll, string input, string output)
    {
        byte[] open;
        try
        {
            var function = Assembly.LoadFrom(Path.GetFullPath(dll)).GetType("DigitalSea.Scipio", true).GetMethod("www", BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic, new[] { typeof(byte[]) })
                ?? throw new MissingMethodException("DigitalSea.Scipio", "www");
            var bundle = File.ReadAllBytes(input);
            open = IsOpen(bundle) ? bundle : (byte[])function.Invoke(null, new object[] { bundle });
        }
        catch (Exception e)
        {
            Console.Error.WriteLine($"{input}: {(e is TargetInvocationException { InnerException: { } inner } ? inner : e).Message}");
            return 1;
        }
        if (!IsOpen(open))
        {
            Console.Error.WriteLine($"{input}: what comes out isn't a Unity bundle. Either the file is something else or the game changed the way it scrambles it");
            return 1;
        }
        File.WriteAllBytes(output + ".tmp", open);
        File.Move(output + ".tmp", output, true);
        return 0;
    }

    static bool IsOpen(byte[] bundle) => bundle.AsSpan().StartsWith("UnityFS\0"u8);
}
