using System;
using System.Collections;
using System.Reflection;
using LuaInterface;
using UnityEngine;

namespace Native
{
    /// <summary>
    /// Loads that never end. The game loads up to 31 things at a time and keeps the rest waiting for a slot; one that
    /// blows up halfway doesn't give its slot back, and with none left nothing loads again until the game is
    /// reopened. It is the same on a phone. There are two ways to get there, and both are logged.
    /// </summary>
    public static class Loads
    {
        static readonly Func<ResourceMgr, string, string, string[], string> realName = (Func<ResourceMgr, string, string, string[], string>)Delegate.CreateDelegate(
            typeof(Func<ResourceMgr, string, string, string[], string>), typeof(ResourceMgr).GetMethod("GetRealAssetName", BindingFlags.Instance | BindingFlags.NonPublic));

        /// <summary>
        /// A picture that isn't in its bundle (the "frame7" frame of weaponframes, which the official client doesn't
        /// have). The original blows up when it is asked for; here it is logged and the slot is given back. Whoever
        /// asked gets no answer, as before: with a "nothing" they would empty the image and leave a white square.
        /// </summary>
        [Patch("azurlane.references", "ResourceMgr", "LoadAssetAsync", 4)]
        public static void Load(ResourceMgr self, string bundle, string wanted, Type type, Action<UnityEngine.Object> done)
        {
            bundle = bundle.ToLower();
            self.LoadPreAssetBundle(bundle, (ab, finish) => self.StartCoroutine(LoadOne(self, ab, bundle, wanted, type, done, finish)));
        }

        static IEnumerator LoadOne(ResourceMgr self, AssetBundle ab, string bundle, string wanted, Type type, Action<UnityEngine.Object> done, Action finish)
        {
            if (ab == null)
            {
                if (done != null) done(null);
                yield break;
            }
            string exact = realName(self, bundle, wanted, ab.GetAllAssetNames());
            if (exact == null) Debug.LogError("Could not found object: " + wanted + " in assetbundle: " + ab.name);
            else
            {
                var request = type == null ? ab.LoadAssetAsync(exact) : ab.LoadAssetAsync(exact, type);
                yield return request;
                if (request.asset == null) Debug.LogError("Could not found object: " + exact + " in assetbundle: " + ab.name);
                if (done != null) done(request.asset);
            }
            if (finish != null) finish();
        }

        /// <summary>
        /// An error in the Lua that receives what was loaded (the Frostfall map loses five slots every time it
        /// opens). It is logged as before, but doesn't cut short whoever called.
        /// </summary>
        [Patch("Assembly-CSharp", "DelegateFactory/System_Action_UnityEngine_Object_Event", "Call", 1)]
        public static void Deliver(LuaDelegate self, UnityEngine.Object what)
        {
            try
            {
                self.func.BeginPCall();
                self.func.Push(what);
                self.func.PCall();
                self.func.EndPCall();
            }
            catch (Exception e) { Debug.LogException(e); }
        }

        /// <summary>The same for whoever asks for several at once.</summary>
        [Patch("Assembly-CSharp", "DelegateFactory/System_Action_UnityEngine_Objects_Event", "Call", 1)]
        public static void DeliverMany(LuaDelegate self, UnityEngine.Object[] what)
        {
            try
            {
                self.func.BeginPCall();
                self.func.Push(what);
                self.func.PCall();
                self.func.EndPCall();
            }
            catch (Exception e) { Debug.LogException(e); }
        }
    }
}
