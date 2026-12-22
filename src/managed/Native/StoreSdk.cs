using System;
using System.Collections;
using System.IO;
using UnityEngine;

namespace Native
{
    /// <summary>
    /// The store's SDK doesn't exist on Windows and the game waits for it: once the game has finished loading, it is
    /// told that the SDK is ready. The login is the server's own (server_config.txt).
    /// </summary>
    public class StoreSdk : MonoBehaviour
    {
        void Awake()
        {
            DontDestroyOnLoad(gameObject);
            Application.runInBackground = true;
            StartCoroutine(Answer());
        }

        IEnumerator Answer()
        {
            File.WriteAllText(Path.Combine(Application.persistentDataPath, "server_config.txt"), "");
            // the Lua state is built on another thread: it isn't touched until the game adds its LuaLooper
            while (LuaScriptMgr.Inst == null || LuaScriptMgr.Inst.GetComponent<LuaLooper>() == null) yield return null;
            const string loaded = "NATIVE_LOADED = pg and pg.m02 and pg.playerResUI and onInit_YoStar and true or nil";
            while (true)
            {
                yield return new WaitForSecondsRealtime(0.3f);
                try
                {
                    var l = LuaScriptMgr.Inst.luaState;
                    l.DoString(loaded, "native");
                    if (l["NATIVE_LOADED"] == null) continue;
                    Phone.ApplyLua();
                    l.DoString(Account.Lua() + "onInit_YoStar({R_CODE = 0})", "native");
                }
                catch (Exception e) { Debug.LogError("[native] " + e.Message); }
                Debug.Log("[native] store SDK reported ready after " + Time.realtimeSinceStartup + " s"); yield break;
            }
        }
    }
}
