using System.Collections.Generic;
using System.Linq;
using UnityEngine;

namespace Native
{
    /// <summary>What the original game gets wrong in its 3D scenes: the island and the rooms.</summary>
    public static class Scenery
    {
        /// <summary>
        /// When a map went away its lightmaps stayed in LightmapSettings, and with that on the graphics card: about
        /// 12 MB for each change of map on the island. Bakery counts them by slot, and the slots move when Unity adds
        /// its own. This releases the ones that belong to this map and to no other.
        /// </summary>
        [Patch("BakeryRuntimeAssembly", "ftLightmapsStorage", "OnDestroy", 0)]
        public static void ReleaseLightmaps(MonoBehaviour map)
        {
            var field = map.GetType().GetField("maps");
            var own = new HashSet<Texture2D>((List<Texture2D>)field.GetValue(map));
            foreach (var other in Object.FindObjectsOfType(map.GetType(), true))
                if (other != map) own.ExceptWith((List<Texture2D>)field.GetValue(other));
            var lightmaps = LightmapSettings.lightmaps;
            // the first one stays: if it were empty, Bakery would take it out and shift those of the maps that follow
            for (int i = 1; i < lightmaps.Length; i++)
                if (lightmaps[i].lightmapColor != null && own.Contains(lightmaps[i].lightmapColor)) lightmaps[i] = new LightmapData();
            int n = lightmaps.Length;
            while (n > 1 && lightmaps[n - 1].lightmapColor == null) n--;
            LightmapSettings.lightmaps = lightmaps.Take(n).ToArray();
        }
    }
}
