// The server the game plays on. This is the part of the launcher that could do harm: a PC can have more than one server,
// each with somebody's progress. The rule, checked before every action, is that this program opens, asks and closes only
// the belfast.exe of one folder, and with the data of that folder: server\, beside it, or the one the person wrote in the
// options (server=). It never looks for one by itself. checks\test_launcher.py proves it.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Net;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;

class Server
{
    public readonly int Port;
    public readonly string Folder;
    readonly int admin;
    readonly bool chosen;
    readonly string root, folder, exe, mark, settings;

    /// <summary>With said, the folder of another server of this PC; without it, the installation's.</summary>
    public Server(int port, string root, string game, string said)
    {
        Port = port;
        admin = port == 80 ? 8081 : port + 1;
        this.root = root;
        chosen = said != "";
        Folder = folder = chosen ? Whole(said) : root + @"\server";
        exe = folder + @"\bin\belfast.exe";
        mark = Path.Combine(game, @"user\server-open.txt");
        settings = port == 80 ? null : Path.Combine(game, @"user\local_cdn.json");  // prepare.py writes it, with the ports moved
    }

    /// <summary>The same rule as tools\paths.py: a whole path, on a disk of this PC. SQLite doesn't hold a save written through the network.</summary>
    static string Whole(string said)
    {
        if (!Regex.IsMatch(said, @"^[A-Za-z]:[\\/]")) throw new Notice("server=" + said + " is not a whole path on this PC: it is written from the disk's letter, for example C:\\belfast, in game\\user\\launcher.txt.");
        if (new DriveInfo(said.Substring(0, 1)).DriveType == DriveType.Network) throw new Notice("server=" + said + " is on a disk of the network, and the save has to be on one of this PC. It is written in game\\user\\launcher.txt.");
        return Path.GetFullPath(said).TrimEnd('\\');
    }

    /// <summary>
    /// The installation's folder, and not a link to another one: its server would be the other one's. The one the person
    /// wrote can be a link; what is inside has to be there, and not in a third one.
    /// </summary>
    void OnlyHere()
    {
        if (!File.Exists(exe))
            throw new Notice("The server is not in " + folder + ". " + (chosen ? "It is what the line server= says, in game\\user\\launcher.txt: the folder has to be the one with bin\\belfast.exe and data inside." : "INSTALL.md, step 3, says how to put it there."));
        string real = chosen ? Native.RealPath(folder) : Native.RealPath(root) + @"\server";
        foreach (string f in new[] { "", @"\bin", @"\bin\belfast.exe", @"\data", @"\data\EN\server", @"\.cache", @"\.cache\belfast.db" })
            if ((File.Exists(folder + f) || Directory.Exists(folder + f)) && !Native.RealPath(folder + f).Equals(real + f, StringComparison.OrdinalIgnoreCase))
                throw new Notice((chosen ? folder : "server") + f + " is a link to another folder:\n" + Native.RealPath(folder + f) + "\n\nThis program only opens a server with its program, its data and its save together, so as not to touch the progress of another one. Put a copy there instead of the link"
                    + (chosen ? "." : ", or write in game\\user\\launcher.txt which server you want to play on: server=<its folder>."));
        if (Native.Links(folder + @"\.cache\belfast.db") > 1)
            throw new Notice("The save, " + (chosen ? folder : "server") + "\\.cache\\belfast.db, is the same file as one in another folder (a hard link), and two servers would write in it. Put a copy there.");
    }

    /// <summary>Whether that process is the belfast.exe of this folder. When Windows doesn't say, it isn't.</summary>
    bool Ours(int id)
    {
        string f = id == 0 ? "" : Native.ProgramOf(id);
        return f != "" && Native.RealPath(f).Equals(Native.RealPath(exe), StringComparison.OrdinalIgnoreCase);
    }

    /// <summary>The process of this folder's server that has the port, or 0.</summary>
    int Id { get { int id = Net.OwnerOf(Port); return Ours(id) ? id : 0; } }

    /// <summary>
    /// Its other port, where the game gets the server's tables from (0 if it has none). Without it the server opens just the
    /// same and the game doesn't let anybody in, without saying that this is why.
    /// </summary>
    int FilesPort
    {
        get
        {
            if (settings != null) return Port + 10;
            // as the server looks for it: the installation's own file and, without it, the client pack's
            string f = new[] { folder + @"\data\EN\server\local_cdn.json", folder + @"\client-pack\local_cdn.json" }.FirstOrDefault(File.Exists);
            var m = Regex.Match(f == null ? "" : File.ReadAllText(f), "\"listen\":\\s*\"[^\"]*:(\\d+)\"");
            return m.Success ? int.Parse(m.Groups[1].Value) : 0;
        }
    }

    /// <summary>What it answers on one of its ports, or "". The port has to be of this folder's server.</summary>
    string Ask(int port, string what)
    {
        int id = Id;
        if (id == 0 || Net.OwnerOf(port) != id) return "";
        try
        {
            var p = (HttpWebRequest)WebRequest.Create("http://127.0.0.1:" + port + what);
            p.Proxy = null; p.Timeout = p.ReadWriteTimeout = 3000;
            using (var r = new StreamReader(p.GetResponse().GetResponseStream(), Encoding.UTF8)) return r.ReadToEnd();
        }
        catch (WebException) { return ""; }
        catch (IOException) { return ""; }
    }

    /// <summary>The game asks the same: the server answers "bad args" on its port.</summary>
    bool Answers() { return Ask(Port, "/?cmd=test?").StartsWith("bad args"); }

    /// <summary>The commanders that are playing now: a second one with the same account would go on writing the same progress.</summary>
    string Playing() { return string.Join(", ", Regex.Matches(Ask(admin, "/api/online"), "\"name\":\"([^\"]*)\"").Cast<Match>().Select(x => x.Groups[1].Value)); }

    /// <summary>The same, giving the one that just left (or crashed) a few seconds to go from the list.</summary>
    public string StillPlaying()
    {
        string who = Playing();
        for (int i = 0; i < 10 && who != ""; i++) { Thread.Sleep(500); who = Playing(); }
        return who;
    }

    /// <summary>The commanders of the server: account and how to show it. Null if it doesn't answer, which isn't having none.</summary>
    public List<KeyValuePair<string, string>> Commanders()
    {
        string r = "";
        for (int i = 0; i < 10 && r == ""; i++) { if (i > 0) Thread.Sleep(500); r = Ask(admin, "/api/commanders"); }
        if (r == "") return null;
        return Regex.Matches(r, "\"account_id\":(\\d+),\"name\":\"((?:[^\"\\\\]|\\\\.)*)\",\"level\":(\\d+)").Cast<Match>()
            .Select(x => new KeyValuePair<string, string>("#" + x.Groups[1].Value, Regex.Unescape(x.Groups[2].Value) + ", level " + x.Groups[3].Value)).ToList();
    }

    /// <summary>Leaves it running. It writes down whether it opened it, to close it later even if this program is cut in the middle.</summary>
    public void Open(Action<string> say)
    {
        OnlyHere();
        int id = Net.OwnerOf(Port);
        if (id != 0 && !Ours(id)) throw new Notice(Taken(Port, id));
        if (id == 0)
        {
            // two servers over the same save would write over each other: one that is closing is waited for
            int stray = 0;
            for (int i = 0; i < 40 && (stray = Process.GetProcessesByName("belfast").Select(x => x.Id).FirstOrDefault(Ours)) != 0; i++) Thread.Sleep(500);
            if (stray != 0) throw new Notice("The server this game plays on is already open (" + stray + "), but not on port " + Port + ". Close it, or write its port in game\\user\\launcher.txt (port=), and open the game again.");
            foreach (int p in new[] { FilesPort, admin })
                if (p != 0 && (id = Net.OwnerOf(p, true)) != 0) throw new Notice(Taken(p, id));
            say("Opening the server...");
            var since = DateTime.Now;
            using (var p = Start())
            {
                File.WriteAllText(mark, Signature(p.Id));
                // first whether it listens: at a closed port Windows insists for two seconds on each request
                for (var t = Stopwatch.StartNew(); t.Elapsed.TotalSeconds < 60 && !p.Ended && Net.OwnerOf(Port) != p.Id; ) Thread.Sleep(200);
                id = Net.OwnerOf(Port);
                if (id != p.Id) throw new Notice("The server did not start.\n\n" + (LastError(since) ?? "Its log is in " + folder + "\\logs."));
            }
            Native.NoSelection(id);
        }
        for (int i = 0; !Answers(); i++)
        {
            if (i == 5) throw new Notice("The server is open but doesn't answer. Look at its window; if it is stuck, close it and open the game again.");
            Thread.Sleep(1000);
        }
        // open from before, or Windows didn't give it the port: the server goes on without it until it is opened again
        int files = FilesPort, other;
        for (int i = 0; files != 0 && (other = Net.OwnerOf(files)) != id; i++)
        {
            if (i == 5)
                throw new Notice("The server is open, but without port " + files + ", where the game gets its tables from"
                    + (other == 0 ? "" : ": " + Who(other) + " has it") + ". Close " + (other == 0 ? "" : "that program and ") + "the server, and open the game again.");
            Thread.Sleep(1000);
        }
    }

    /// <summary>Its own console, minimized: that way it can be looked at, and asked to close in order.</summary>
    Child Start()
    {
        var p = new ProcessStartInfo(exe, "--region EN --listen 127.0.0.1:" + Port + " --server-host 10.0.2.2 --server-port " + Port
            + " --admin 127.0.0.1:" + admin + " --db \"" + folder + "\\.cache\\belfast.db\"") { WorkingDirectory = folder, UseShellExecute = false };
        // a variable set in this PC for another server would take this one to its data
        foreach (string k in p.EnvironmentVariables.Keys.Cast<string>().Where(k => k.StartsWith("BELFAST_", StringComparison.OrdinalIgnoreCase)).ToList()) p.EnvironmentVariables.Remove(k);
        if (settings != null) p.EnvironmentVariables["BELFAST_LOCAL_CDN"] = settings;
        return Native.StartInConsole(p, "Azur Lane server");
    }

    static string Who(int id)
    {
        string f = Native.ProgramOf(id);
        try { return (f != "" ? f : Process.GetProcessById(id).ProcessName) + " (" + id + ")"; } catch (ArgumentException) { return "another program"; }
    }

    static string Taken(int port, int id)
    {
        return "Port " + port + ", which the game's server uses, is taken by another program:\n" + Who(id)
            + (Path.GetFileName(Native.ProgramOf(id)).StartsWith("belfast", StringComparison.OrdinalIgnoreCase) ? "\nIt is the server of another installation, with its own progress: this one doesn't touch it. If it is the one you want to play on, write its folder in game\\user\\launcher.txt: server=<folder>." : "")
            + "\n\nClose it and try again, or give this server another port: port=18380 in game\\user\\launcher.txt.";
    }

    /// <summary>The last error the server wrote since then, or null.</summary>
    string LastError(DateTime since)
    {
        var d = new DirectoryInfo(folder + @"\logs");
        var f = d.Exists ? d.GetFiles("*.log").OrderByDescending(x => x.LastWriteTime).FirstOrDefault(x => x.LastWriteTime >= since) : null;
        if (f == null) return null;
        string r;
        using (var l = new StreamReader(new FileStream(f.FullName, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))) r = l.ReadToEnd().Split('\n').LastOrDefault(x => x.Contains("| ERROR |"));
        return r == null ? null : r.Substring(r.LastIndexOf(" | ") + 3).Trim();
    }

    /// <summary>A process for sure: Windows gives the number again after it ends, but not with the same time.</summary>
    static string Signature(int id) { return id + " " + Native.CreatedAt(id); }

    /// <summary>The one that is running is this folder's, and this program opened it.</summary>
    public bool Mine { get { int id = Id; return id != 0 && File.Exists(mark) && File.ReadAllText(mark) == Signature(id); } }

    public void Close()
    {
        int id = Id;
        using (var p = Native.Hold(id))  // while it is held, Windows can't give its number to another program
        {
            if (p == null || !Mine || Id != id) return;
            bool asked = Native.Break(id, Ours);
            for (int i = 0; i < 80 && asked && !p.Ended; i++) Thread.Sleep(250);
            Log.Write("server: " + (p.Ended ? "closed in order (" : asked ? "asked to close, and still open (" : "it could not be asked to close (") + id + ")");
            if (!p.Ended) throw new Notice("The server didn't close. Look at its window, \"Azur Lane server\".");
        }
        File.Delete(mark);
    }
}
