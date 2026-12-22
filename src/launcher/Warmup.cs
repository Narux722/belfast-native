// The antivirus reads the whole of every program the first time it is opened, and a few hours later it forgets: some
// 100 ms for a DLL, and the engine opens more than 150, one after another. Here they are opened before, many at a time,
// while the rest is prepared; the antivirus does work in parallel. It only reads.
using System;
using System.Collections.Concurrent;
using System.IO;
using System.Linq;
using System.Threading;

static class Warmup
{
    const int Threads = 16;

    /// <summary>It comes back at once. Nobody has to wait for it: if the game opens before, it still goes ahead of it.</summary>
    public static void Start(string game)
    {
        // in the order the engine will ask for them
        var all = Directory.GetFiles(game, "*.exe").Concat(Directory.GetFiles(game, "*.dll"));
        foreach (var c in new[] { @"MonoBleedingEdge\EmbedRuntime", @"AzurLane_Data\Managed", @"AzurLane_Data\Plugins", "AzurLane_Data", "MonoBleedingEdge" })
            if (Directory.Exists(Path.Combine(game, c))) all = all.Concat(Directory.GetFiles(Path.Combine(game, c), "*", SearchOption.AllDirectories));
        var queue = new ConcurrentQueue<string>(all.Distinct());
        for (int i = 0; i < Threads; i++)
            new Thread(() =>
            {
                string f;
                while (queue.TryDequeue(out f))
                    try { using (var s = new FileStream(f, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete, 1)) s.ReadByte(); }
                    catch (IOException) { }
                    catch (UnauthorizedAccessException) { }
            }) { IsBackground = true }.Start();
    }
}
