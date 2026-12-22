// A server that is only its doors: it says what the launcher asks, and writes down when it is opened and closed.
using System;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;

static class FakeServer
{
    static readonly string Notes = Path.Combine(Directory.GetCurrentDirectory(), "events.txt");
    static void Note(string what) { lock (Notes) File.AppendAllText(Notes, what + "\r\n"); }

    static int PortOf(string text) { return int.Parse(text.Substring(text.LastIndexOf(':') + 1)); }

    static void Serve(int port, Func<string, string> answer)
    {
        var l = new TcpListener(IPAddress.Loopback, port);
        l.Start();
        new Thread(() =>
        {
            while (true)
                using (var c = l.AcceptTcpClient())
                    try
                    {
                        var r = new StreamReader(c.GetStream());
                        string first = r.ReadLine() ?? "";
                        while (!string.IsNullOrEmpty(r.ReadLine())) { }
                        byte[] b = Encoding.UTF8.GetBytes(answer(first));
                        byte[] h = Encoding.ASCII.GetBytes("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " + b.Length + "\r\n\r\n");
                        c.GetStream().Write(h, 0, h.Length); c.GetStream().Write(b, 0, b.Length);
                    }
                    catch (IOException) { }
        }) { IsBackground = true }.Start();
    }

    static int Main(string[] a)
    {
        string listen = a[Array.IndexOf(a, "--listen") + 1], admin = a[Array.IndexOf(a, "--admin") + 1], db = a[Array.IndexOf(a, "--db") + 1];
        string cdn = Environment.GetEnvironmentVariable("BELFAST_LOCAL_CDN") ?? @"client-pack\local_cdn.json";
        Note("opened " + db + " data=" + Environment.GetEnvironmentVariable("BELFAST_DATA") + " cdn=" + cdn);
        var end = new ManualResetEvent(false);
        Console.CancelKeyPress += (s, e) => { e.Cancel = true; Note("closed"); end.Set(); };
        if (File.Exists("broken")) { Directory.CreateDirectory("logs"); File.WriteAllText(@"logs\today.log", "2026-01-01 | ERROR | Server/Run | the save is broken\n"); return 1; }
        Serve(PortOf(listen), x => "bad args");
        Serve(PortOf(admin), x => x.Contains("/api/commanders") && File.Exists("commanders.json") ? File.ReadAllText("commanders.json") : "[]");
        if (File.Exists(cdn)) Serve(PortOf(Regex.Match(File.ReadAllText(cdn), "\"listen\":\\s*\"([^\"]*)\"").Groups[1].Value), x => "");
        end.WaitOne();
        return 0;
    }
}
