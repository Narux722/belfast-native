using System;
using System.Diagnostics;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Security.Cryptography;
using System.Threading;
using UnityEngine;
using Debug = UnityEngine.Debug;

namespace Native
{
    /// <summary>
    /// One player, on this PC: the server is always the one at 127.0.0.1. What guarantees that nothing leaves this PC
    /// is src/shims/network.c, which every connection of the process goes through.
    /// </summary>
    public static class Network
    {
        public static void Setup()
        {
            string host = "127.0.0.1"; int port = 80;
            string f = Path.Combine(Startup.Folder, "server.txt");
            if (File.Exists(f)) { var p = File.ReadAllText(f).Trim().Split(':'); host = p[0]; port = int.Parse(p[1]); }
            NetConst.GATEWAY_HOST = NetConst.PROXY_GATEWAY_HOST = NetConst.INIT_GATEWAY_HOST = host;
            NetConst.GATEWAY_PORT = NetConst.PROXY_GATEWAY_PORT = NetConst.INIT_GATEWAY_PORT = port;
            NetConst.ProxyList = new UrlInfo[] { new UrlInfo(host, port) };
            Debug.Log("[native] server " + host + ":" + port);
            Overlay.Open();
            ServerTables.Fetch(host, port);
        }

        /// <summary>
        /// The game asks whether there is a network. The server on this PC can always be reached, also without
        /// internet.
        /// </summary>
        [Patch("UnityEngine.CoreModule", "UnityEngine.Application", "get_internetReachability", 0)]
        public static NetworkReachability Reachability() { return NetworkReachability.ReachableViaLocalAreaNetwork; }
    }

    /// <summary>
    /// What the server changes in the game's tables: the file servidor/tablas of its CDN. It is brought every time
    /// the game starts, from the server it is about to log in to, while the game loads, and checked against its list.
    /// Without it the game doesn't log in (the client pack makes sure of that).
    /// </summary>
    public static class ServerTables
    {
        public const string Name = "servidor/tablas";
        const int Attempts = 20;
        static string file, host, md5;
        static int port, checking;
        static Thread thread;

        /// <summary>What the server answered when asked for its version, and how long ago.</summary>
        public static p10.sc_10801 Reply { get; private set; }
        public static Stopwatch SinceReply { get; private set; }

        /// <summary>The server now gives other tables: its rotation, its rules or its day changed.</summary>
        public static volatile bool Changed;

        public static void Fetch(string h, int p)
        {
            host = h; port = p; file = Overlay.Folder + Name;
            Directory.CreateDirectory(Path.GetDirectoryName(file));
            thread = new Thread(() =>
            {
                for (int i = 1; ; i++)
                {
                    try { Debug.Log("[native] server tables: " + Download()); return; }
                    catch (Exception e)
                    {
                        if (i < Attempts) { Thread.Sleep(500); continue; }  // the server is just starting
                        File.Delete(file);
                        Debug.LogError("[native] without the server's tables: " + e.Message);
                        return;
                    }
                }
            }) { IsBackground = true };
            thread.Start();
        }

        /// <summary>Whether they have arrived, or it is known that they won't.</summary>
        public static bool Ready { get { return !thread.IsAlive; } }

        /// <summary>The file, once it has finished arriving.</summary>
        public static string Wait() { thread.Join(); return file; }

        /// <summary>
        /// The game reads them only once, when it starts. If the connection was lost and the server came back with
        /// other tables, it would go on playing with the old ones: every time it connects, this checks that they are
        /// the same.
        /// </summary>
        [Before("Assembly-CSharp", "Connection", "Connect", 0)]
        public static void OnConnect(Connection c)
        {
            if (md5 == null || Interlocked.Exchange(ref checking, 1) == 1) return;
            ThreadPool.QueueUserWorkItem(_ =>
            {
                try { string cdn; if (ListedMd5(out cdn) != md5) { md5 = null; Changed = true; } }
                catch (Exception) { }  // without a server the game already says so
                finally { checking = 0; }
            });
        }

        static string Download()
        {
            string cdn, wanted = ListedMd5(out cdn), said = "up to date, ";
            if (!File.Exists(file) || Md5(File.ReadAllBytes(file)) != wanted)
            {
                byte[] b;
                using (var w = new WebClient { Proxy = null }) b = w.DownloadData(cdn + "resource/" + wanted);
                if (Md5(b) != wanted) throw new InvalidDataException("they arrived broken: " + Md5(b) + " instead of " + wanted);
                File.WriteAllBytes(file + ".new", b);
                File.Delete(file);
                File.Move(file + ".new", file);
                said = b.Length + " bytes, ";
            }
            md5 = wanted;
            return said + wanted;
        }

        /// <summary>The md5 of the tables in the bundle list of the server's CDN.</summary>
        static string ListedMd5(out string cdn)
        {
            var v = AskVersion();
            string main = v.version.Find(x => x.StartsWith("$azhash$"));
            if (v.cdn_list.Count == 0 || main == null) throw new InvalidDataException("the server doesn't offer a local CDN");
            cdn = v.cdn_list[0].TrimEnd('/') + "/android/";
            using (var w = new WebClient { Proxy = null })
                foreach (var x in w.DownloadString(cdn + "hash/" + main).Split('\n'))
                    if (x.StartsWith(Name + ",")) return x.Trim().Split(',')[2];
            throw new InvalidDataException("the server's list doesn't name " + Name);
        }

        /// <summary>CS_10800 / SC_10801, the first thing the game asks: the version, its lists and the CDN.</summary>
        static p10.sc_10801 AskVersion()
        {
            using (var c = new TcpClient { ReceiveTimeout = 15000 })
            {
                c.Connect(IPAddress.Parse(host), port);
                var s = c.GetStream();
                var m = new MemoryStream();
                ProtoBuf.Serializer.Serialize(m, new p10.cs_10800 { state = (uint)NetConst.GatewayState, platform = "0" });
                byte[] d = m.ToArray(), p = new byte[7 + d.Length];
                p[0] = (byte)((5 + d.Length) >> 8); p[1] = (byte)(5 + d.Length);
                p[3] = 10800 >> 8; p[4] = 10800 & 255;
                d.CopyTo(p, 7);
                s.Write(p, 0, p.Length);
                byte[] head = Read(s, 7), r = Read(s, (head[0] << 8 | head[1]) - 5);
                if ((head[3] << 8 | head[4]) != 10801) throw new InvalidDataException("it doesn't answer like the game's server");
                SinceReply = Stopwatch.StartNew();
                return Reply = ProtoBuf.Serializer.Deserialize<p10.sc_10801>(new MemoryStream(r));
            }
        }

        static byte[] Read(Stream s, int n)
        {
            var b = new byte[n];
            for (int i = 0, k; i < n; i += k) if ((k = s.Read(b, i, n - i)) <= 0) throw new EndOfStreamException("the server hung up");
            return b;
        }

        static string Md5(byte[] b) { using (var m = MD5.Create()) return BitConverter.ToString(m.ComputeHash(b)).Replace("-", "").ToLowerInvariant(); }
    }
}
