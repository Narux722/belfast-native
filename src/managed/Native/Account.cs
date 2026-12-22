using System.Collections.Generic;
using System.IO;
using System.Text;

namespace Native
{
    /// <summary>
    /// The account the game logs in with, without its panel. account.txt has one of two:
    ///   user:password   the server's own login (belfast account link)
    ///   #1234567890     an account made through the store's SDK, by its number. The server takes that number
    ///                   from the name the SDK sends (32-bit FNV-1a) and asks for no password, so it is sent
    ///                   a text that gives that number.
    /// </summary>
    public static class Account
    {
        /// <summary>
        /// The Lua that logs in with it, when the game opens and when it comes back after a disconnection. Empty
        /// without account.txt.
        /// </summary>
        public static string Lua()
        {
            string f = Path.Combine(Startup.Folder, "account.txt");
            if (!File.Exists(f)) return "";
            string t = File.ReadAllText(f).Trim(), data;
            if (t.StartsWith("#")) data = "type = 1, arg1 = 'yostar', arg2 = " + Quote(NameFor(uint.Parse(t.Substring(1)))) + ", arg3 = ''";
            else
            {
                var c = t.Split(new[] { ':' }, 2);
                data = "type = 2, arg1 = " + Quote(c[0]) + ", arg2 = " + Quote(c.Length > 1 ? c[1] : "");
            }
            // The game would remember the account as one of the store's, and back at the login it would erase the
            // password and leave the panel up: this way it logs in again after the message. Not if another session
            // took over (1): the panel stays, and it logs in only when its button is pressed. The panel knows the
            // account from the moment it appears, because the message can also be closed with its cross, and then the
            // game doesn't go on.
            return "UserProxy.getLastLoginUser = function() return User.New({" + data + "}) end "
                + "local panel = LoginScene.switchToLogin LoginScene.switchToLogin = function(s) panel(s) s:setLastLogin(UserProxy.getLastLoginUser()) s:setAutoLogin() end "
                + "local enter = LoginScene.autoLogin LoginScene.autoLogin = function(s) "
                + "s:setLastLogin(UserProxy.getLastLoginUser()) s:setAutoLogin() if s.contextData.code ~= 1 then enter(s) end end ";
        }

        static string Quote(string s) { return "'" + s.Replace("\\", "\\\\").Replace("'", "\\'") + "'"; }

        /// <summary>
        /// Ten or eleven digits whose FNV-1a hash is n: five from the start that meet the ones worked back from the
        /// end.
        /// </summary>
        static string NameFor(uint n)
        {
            const uint P = 16777619, Inverse = 899433627;  // P * Inverse = 1 in 32 bits
            var halves = new Dictionary<uint, int>();
            for (int i = 0; i < 100000; i++)
            {
                uint h = 2166136261;
                foreach (char c in i.ToString("D5")) h = (h ^ c) * P;
                halves[h] = i;
            }
            for (int j = 0; ; j++)
            {
                string tail = j.ToString("D5");
                uint h = n;
                for (int k = tail.Length - 1; k >= 0; k--) h = h * Inverse ^ tail[k];
                int i;
                if (halves.TryGetValue(h, out i)) return i.ToString("D5") + tail;
            }
        }
    }
}
