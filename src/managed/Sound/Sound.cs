using CriWare.CriMana;
using CriWare.CriMana.Detail;
using Native;
using UnityEngine;

namespace Sound
{
    /// <summary>
    /// Sound and video go through the game's own C# wrapper; the part of CRI under it is our cri_ware_unity.dll
    /// (src/audio). Here, only what that wrapper does differently for being the Android one.
    /// </summary>
    public static class OnWindows
    {
        /// <summary>They ask for Android with AndroidJavaClass.</summary>
        [Patch("CriMw.CriWare.Runtime", "CriWare.CriManaPlugin", "SetConfigAdditonalParameters_ANDROID", 2)]
        public static void ConfigureVideo(bool h264, bool vp9) { }

        [Patch("CriMw.CriWare.Runtime", "CriWare.CriAtomPlugin", "SetConfigAdditionalParameters_ANDROID", 8)]
        public static void ConfigureSound(bool a, int b, int c, int d, int e, bool f, bool g, int h) { }

        /// <summary>
        /// Who uploads the frames to the graphics card: without the OpenGL ES one,
        /// RendererResourceSofdecPrimeYuvRawData is left, which takes them from memory.
        /// </summary>
        [Patch("CriMw.CriWare.Runtime", "CriWare.CriMana.Detail.AutoResisterRendererResourceFactories/RendererResourceFactoryAndroidSofdecPrimeYuvLegacyGles2", "CreateRendererResource", 4)]
        public static RendererResource NoGles(AutoResisterRendererResourceFactories.RendererResourceFactoryAndroidSofdecPrimeYuvLegacyGles2 self, int video, MovieInfo info, bool additive, Shader userShader) { return null; }

        /// <summary>A video in the bundle folder is opened by its path.</summary>
        [Patch("Assembly-CSharp", "CriManaCpkUI", "GetCpkPath", 1)]
        public static string VideoPath(CriManaCpkUI self, string shortName)
        {
            return Bundles.FileFor(Bundles.Root + shortName);
        }
    }
}
