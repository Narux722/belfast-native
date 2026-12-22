namespace Native
{
    /// <summary>
    /// The bundle with the game's Lua, scripts64. The official one comes scrambled and the game opens it every time it
    /// starts; converted for Windows it is kept open (patcher --unscramble), so it goes straight through. The game
    /// still opens a scrambled one by itself.
    /// </summary>
    public static class Scripts
    {
        [Shortcut("azurlane.references", "DigitalSea.Scipio", "www", 1)]
        public static byte[] AlreadyOpen(byte[] bundle)
        {
            const string Header = "UnityFS\0";
            if (bundle.Length < Header.Length) return null;
            for (int i = 0; i < Header.Length; i++) if (bundle[i] != Header[i]) return null;
            return bundle;
        }
    }
}
