using System;
using System.Collections;
using System.Reflection;
using Live2D.Cubism.Rendering.Masking;

namespace Native
{
    /// <summary>
    /// A Live2D that went away left its textures in memory forever: about 32 MB each, one for every time the
    /// secretary is loaded again (the same on a phone). Cubism lists every mask texture for the whole life of the
    /// program and never takes it out, and one left without models doesn't forget the last.
    /// </summary>
    public static class Live2DMasks
    {
        const BindingFlags Inner = BindingFlags.Instance | BindingFlags.Static | BindingFlags.NonPublic;
        static readonly PropertyInfo models = typeof(CubismMaskTexture).GetProperty("CommandSources", Inner), laidOut = typeof(CubismMaskTexture).GetProperty("Sources", Inner);
        static readonly Action<CubismMaskTexture> layOut = (Action<CubismMaskTexture>)Delegate.CreateDelegate(typeof(Action<CubismMaskTexture>), typeof(CubismMaskTexture).GetMethod("ReinitializeSources", Inner));
        static readonly Action<ICubismMaskCommandSource> register = Bind("AddSource"), unregister = Bind("RemoveSource");

        static Action<ICubismMaskCommandSource> Bind(string method)
        {
            return (Action<ICubismMaskCommandSource>)Delegate.CreateDelegate(typeof(Action<ICubismMaskCommandSource>), typeof(CubismMaskCommandBuffer).GetMethod(method, Inner));
        }

        /// <summary>Like the original until the last model leaves.</summary>
        [Patch("live2d.cubism", "Live2D.Cubism.Rendering.Masking.CubismMaskTexture", "RemoveSource", 1)]
        public static void Remove(CubismMaskTexture self, ICubismMaskTextureCommandSource model)
        {
            var current = (IList)models.GetValue(self, null);
            if (current == null || !current.Contains(model)) return;
            current.Remove(model);
            layOut(self);
            if (current.Count > 0) return;
            laidOut.SetValue(self, null, null);
            unregister(self);
        }

        /// <summary>If it gets a model again it goes back to the list: without that its masks wouldn't be drawn.</summary>
        [Before("live2d.cubism", "Live2D.Cubism.Rendering.Masking.CubismMaskTexture", "AddSource", 1)]
        public static void Add(CubismMaskTexture self, ICubismMaskTextureCommandSource model) { register(self); }
    }
}
