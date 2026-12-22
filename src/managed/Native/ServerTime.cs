using System;
using p10;
using UnityEngine;

namespace Native
{
    /// <summary>
    /// The server's time, from before the login. On a phone it comes with the version request; here there is no
    /// version to ask for and main.lua took it from a VersionMgr still at zero: whatever is worked out before logging
    /// in (the dates of Juustagram comments, the title's voice) stayed in 1970. The request for the tables brings it,
    /// and whoever sets the version of the resources sets it (Phone.Start).
    /// </summary>
    static class ServerTime
    {
        public static void Set(sc_10801 r, TimeSpan ago)
        {
            var v = VersionMgr.Inst;
            v.timestamp = (int)(r.timestamp + ago.TotalSeconds);
            v.monday0oclockTimestamp = (int)r.monday_0oclock_timestamp;
            v.realStartUpTimeWhenSetServerTime = Mathf.CeilToInt(Time.realtimeSinceStartup);
            // if the server was slow, main.lua already took it as zero: it is given again, in main.lua's own way
            if (LuaScriptMgr.Inst != null && LuaScriptMgr.Inst.GetComponent<LuaLooper>() != null)
                LuaScriptMgr.Inst.luaState.DoString("if pg and pg.TimeMgr then pg.TimeMgr.GetInstance():_SetServerTime_(VersionMgr.Inst.timestamp, VersionMgr.Inst.monday0oclockTimestamp, VersionMgr.Inst.realStartUpTimeWhenSetServerTime) end", "native/time");
        }
    }
}
