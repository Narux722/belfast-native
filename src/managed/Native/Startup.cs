using System.IO;
using UnityEngine;

namespace Native
{
    /// <summary>Where our part starts: tools/game.py lists both methods in RuntimeInitializeOnLoads.json.</summary>
    public static class Startup
    {
        public static string Folder { get { return Path.GetDirectoryName(Application.dataPath); } }

        /// <summary>
        /// Numbers and letters are always the English ones, which is how the game uses them on a phone. On a Spanish
        /// Windows "1.5" reads as 15; on a Turkish one, "UI" in lower case isn't "ui" and no bundle is ever found.
        /// </summary>
        public static void UseEnglish()
        {
            var c = new System.Globalization.CultureInfo("en-US", false);
            System.Globalization.CultureInfo.DefaultThreadCurrentCulture = System.Globalization.CultureInfo.DefaultThreadCurrentUICulture = c;
            System.Threading.Thread.CurrentThread.CurrentCulture = System.Threading.Thread.CurrentThread.CurrentUICulture = c;
        }

        public static void BeforeScene()
        {
            UseEnglish();
            Network.Setup();
            Speedups.Begin();
        }

        public static void AfterScene()
        {
            Debug.Log("[native] engine " + Application.unityVersion + " on " + Application.platform + ", " + SystemInfo.graphicsDeviceType
                + " " + SystemInfo.graphicsDeviceName + ", ASTC " + SystemInfo.SupportsTextureFormat(TextureFormat.ASTC_6x6)
                + ", BC7 " + SystemInfo.SupportsTextureFormat(TextureFormat.BC7) + ", color " + QualitySettings.activeColorSpace);
            Debug.Log("[native] mobile shaders " + UnityEngine.Rendering.GraphicsSettings.HasShaderDefine(UnityEngine.Rendering.BuiltinShaderDefine.SHADER_API_MOBILE)
                + ", lights " + UnityEngine.Rendering.Universal.UniversalRenderPipeline.maxVisibleAdditionalLights);
            Debug.Log("[native] data in " + Application.persistentDataPath);
            new GameObject("Native.StoreSdk").AddComponent<StoreSdk>().gameObject.AddComponent<GameWindow>();
        }
    }
}
