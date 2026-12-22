using System;
using System.Collections.Generic;
using System.IO;
using UnityEngine;

namespace Native
{
    /// <summary>
    /// The bundles that depend on the server and not on the client: the art of its rotation, the mods only that
    /// server has, and its tables. They are in user/overlay, under the paths of AssetBundles, and are looked at
    /// before the converted client. tools/overlay.py puts them there, except the tables, which ServerTables brings.
    /// </summary>
    public static class Overlay
    {
        static readonly HashSet<string> own = new HashSet<string>(StringComparer.OrdinalIgnoreCase);

        public static string Folder { get; private set; }

        public static void Open()
        {
            Folder = Startup.Folder.Replace('\\', '/') + "/user/overlay/";
            if (File.Exists(Folder + "list.txt")) own.UnionWith(File.ReadAllLines(Folder + "list.txt"));
            Debug.Log("[native] " + own.Count + " bundles in the overlay");
        }

        /// <summary>Whether the overlay has it, by its short path.</summary>
        public static bool Has(string shortName) { return own.Contains(shortName); }

        /// <summary>The file behind one of the game's paths.</summary>
        public static string Locate(string path)
        {
            if (Folder == null || path == null) return path;
            string r = path.Replace('\\', '/');
            if (!r.StartsWith(Bundles.Root, StringComparison.OrdinalIgnoreCase)) return path;
            string shortName = r.Substring(Bundles.Root.Length);
            if (shortName.Equals(ServerTables.Name, StringComparison.OrdinalIgnoreCase)) return ServerTables.Wait();
            return own.Contains(shortName) ? Folder + shortName : path;
        }
    }
}
