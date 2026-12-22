using System.Reflection;
using UnityEngine.UI;

namespace Native
{
    /// <summary>
    /// Buttons that are only hit where there is a picture. This version of Unity throws if the program can't read the
    /// texture, and in the middle of opening a screen that leaves it loading forever (the Senran Kagura medals; the
    /// same happens on a phone). As before that version: the whole rectangle is hit.
    /// </summary>
    public static class AlphaHit
    {
        static readonly FieldInfo threshold = typeof(Image).GetField("m_AlphaHitTestMinimumThreshold", BindingFlags.Instance | BindingFlags.NonPublic);

        [Patch("UnityEngine.UI", "UnityEngine.UI.Image", "set_alphaHitTestMinimumThreshold", 1)]
        public static void Set(Image self, float value)
        {
            if (self.sprite == null || self.sprite.texture.isReadable) threshold.SetValue(self, value);
        }
    }
}
