// Azur Lane.exe: a double click and play. It checks that everything is there, opens the server if it has to, brings the
// bundles up to date, opens the game and, when it closes, leaves the PC as it was.
// Its options are in game\user\launcher.txt (the "Options" button); what it did, in game\user\logs.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;

[assembly: System.Reflection.AssemblyTitle("Azur Lane")]
[assembly: System.Reflection.AssemblyProduct("Azur Lane")]

/// <summary>Something the person can fix: they are told, and the game doesn't open.</summary>
class Notice : Exception { public Notice(string m) : base(m) { } }

class Options
{
    static readonly string[] Initial =
    {
        "# Options of Azur Lane.exe, one to a line. One that is missing takes its usual value.",
        "# on_exit: what to do with the server if this program opened it: ask, close or keep",
        "on_exit=ask",
        "# account: who plays: #<number>, or user:password (INSTALL.md)",
        "account=",
        "# port: another port for the server, if 80 is taken; the next one and the one ten above are used too",
        "port=",
        "# server: the folder of a server that is already in this PC, to play on it with its save; empty, the one in server\\",
        "server=",
    };
    readonly string file;
    readonly List<string> lines;

    public Options(string f)
    {
        file = f;
        if (!File.Exists(f)) { Directory.CreateDirectory(Path.GetDirectoryName(f)); File.WriteAllLines(f, Initial); }
        lines = File.ReadAllLines(f).ToList();
    }

    public string this[string key, string usual = ""]
    {
        get
        {
            string r = lines.LastOrDefault(x => x.StartsWith(key + "="));
            r = r == null ? "" : r.Substring(key.Length + 1).Trim();
            return r == "" ? usual : r;
        }
    }

    public void Set(string key, string value)
    {
        int at = lines.FindLastIndex(x => x.StartsWith(key + "="));
        if (at >= 0) lines[at] = key + "=" + value; else lines.Add(key + "=" + value);
        File.WriteAllLines(file + ".new", lines);
        File.Replace(file + ".new", file, null);  // in one go: a power cut can't leave it without the account
    }

    public int Port
    {
        get
        {
            int p;
            if (!int.TryParse(this["port", "80"], out p) || p < 1 || p > 65000) throw new Notice("port=" + this["port"] + " is not a port: it is a number from 1 to 65000, in\n" + file);
            return p;
        }
    }
}

static class Log
{
    const long Limit = 4 << 20, Total = 64 << 20;
    static string folder;

    public static void Open(string game)
    {
        folder = Path.Combine(game, @"user\logs");
        string log = Path.Combine(game, "log.txt"), mine = Path.Combine(folder, "launcher.txt");
        try { Directory.CreateDirectory(folder); File.AppendAllText(mine, ""); }
        catch (Exception e)
        {
            if (!(e is IOException || e is UnauthorizedAccessException)) throw;
            throw new Notice("The game's folder can't be written in, and the settings and what is downloaded go there:\n" + game
                + "\n\n" + e.Message + "\n\nIf it is in Program Files, on a protected disk or in another user's folder, move it; if its files became read-only when they were copied, take that attribute off.");
        }
        // the log of the last time, with its date and within a size
        Tidy(() => { if (File.Exists(log)) Trim(log, Path.Combine(folder, File.GetLastWriteTime(log).ToString("yyyy-MM-dd HH.mm.ss") + ".txt")); });
        Tidy(() => File.Delete(Path.Combine(game, @"user\network.txt")));
        Tidy(() => { if (File.Exists(mine) && new FileInfo(mine).Length > Limit) Trim(mine, mine); });
        long sum = 0;
        foreach (var f in new DirectoryInfo(folder).GetFiles("20*.txt").OrderByDescending(f => f.Name))
            if ((sum += f.Length) > Total) Tidy(f.Delete);
        // the dumps of the crashes (UnityCrashHandler64.exe) are big: the last five
        foreach (var d in Crashes(game).Skip(5)) Tidy(() => d.Delete(true));
    }

    /// <summary>A file somebody holds (an editor, the antivirus) is left for the next time: nobody stops playing because of the log.</summary>
    static void Tidy(Action what)
    {
        try { what(); }
        catch (IOException e) { Write("log: " + e.Message); }
        catch (UnauthorizedAccessException e) { Write("log: " + e.Message); }
    }

    /// <summary>The folders of the dumps, from the last one to the first.</summary>
    public static IEnumerable<DirectoryInfo> Crashes(string game)
    {
        return Directory.CreateDirectory(Path.Combine(game, @"user\temp")).GetDirectories("Crash_*", SearchOption.AllDirectories).OrderByDescending(d => d.LastWriteTime);
    }

    /// <summary>Of a huge one, the beginning and the end stay: the start and the failure are there.</summary>
    static void Trim(string from, string to)
    {
        var b = new MemoryStream();
        using (var f = File.OpenRead(from))
        {
            var t = new byte[Limit / 4];
            if (f.Length <= Limit) f.CopyTo(b);
            else
            {
                b.Write(t, 0, f.Read(t, 0, t.Length));
                var cut = Encoding.UTF8.GetBytes("\r\n\r\n[... " + (f.Length - Limit) / 1048576 + " MB cut ...]\r\n\r\n");
                b.Write(cut, 0, cut.Length);
                f.Seek(-(Limit - t.Length), SeekOrigin.End);
                f.CopyTo(b);
            }
        }
        File.Delete(from);
        File.WriteAllBytes(to, b.ToArray());
    }

    /// <summary>With the disk full or the file held the line is lost: the game isn't left alone because of the log.</summary>
    public static void Write(string what)
    {
        if (folder == null) return;  // there isn't even a game
        try { lock (typeof(Log)) File.AppendAllText(Path.Combine(folder, "launcher.txt"), DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss  ") + what + Environment.NewLine); }
        catch (IOException) { }
        catch (UnauthorizedAccessException) { }
    }
}

class WaitWindow : Form
{
    readonly Label text = new Label { Bounds = new Rectangle(112, 50, 340, 44), ForeColor = Color.Gainsboro };
    public bool Cancelled, WantsOptions, Over;

    public WaitWindow()
    {
        Text = "Azur Lane"; Icon = Program.Icon;
        ClientSize = new Size(470, 132); FormBorderStyle = FormBorderStyle.None; StartPosition = FormStartPosition.CenterScreen;
        BackColor = Color.FromArgb(28, 34, 48); Font = new Font("Segoe UI", 9.5f);
        Controls.Add(new PictureBox { Bounds = new Rectangle(18, 20, 78, 78), SizeMode = PictureBoxSizeMode.Zoom, Image = new Icon(Icon, 128, 128).ToBitmap() });
        Controls.Add(new Label { Bounds = new Rectangle(110, 18, 340, 28), Text = "Azur Lane", ForeColor = Color.White, Font = new Font("Segoe UI Semibold", 13f) });
        Controls.Add(text);
        Controls.Add(new ProgressBar { Bounds = new Rectangle(0, 128, 470, 4), Style = ProgressBarStyle.Marquee, MarqueeAnimationSpeed = 25 });
        Button("Options", 300, () => { WantsOptions = true; Say("The options, in a moment..."); });
        Button("Cancel", 380, () => { Cancelled = true; Say("Cancelling..."); });
        Program.Scale(this);
    }

    void Button(string what, int x, Action act)
    {
        var l = new LinkLabel { Bounds = new Rectangle(x, 98, 74, 22), Text = what, LinkColor = Color.LightSteelBlue, LinkBehavior = LinkBehavior.HoverUnderline, TextAlign = ContentAlignment.MiddleRight };
        l.LinkClicked += (s, e) => act();
        Controls.Add(l);
    }

    /// <summary>Closing it (Alt+F4, the taskbar) is cancelling: what is under way ends in order and then it goes by itself.</summary>
    protected override void OnFormClosing(FormClosingEventArgs e)
    {
        if (!Over && e.CloseReason != CloseReason.WindowsShutDown) { e.Cancel = Cancelled = true; Say("Cancelling..."); }
        base.OnFormClosing(e);
    }

    public void Say(string what) { if (IsHandleCreated) BeginInvoke((Action)(() => text.Text = what)); }
}

class OptionsDialog : Form
{
    public OptionsDialog(Options o)
    {
        Text = "Azur Lane: options"; Icon = Program.Icon; Font = new Font("Segoe UI", 9.5f);
        ClientSize = new Size(430, 190); FormBorderStyle = FormBorderStyle.FixedDialog; MaximizeBox = MinimizeBox = false; StartPosition = FormStartPosition.CenterScreen;
        var exit = new ComboBox { Bounds = new Rectangle(20, 42, 390, 26), DropDownStyle = ComboBoxStyle.DropDownList };
        var keys = new[] { "ask", "close", "keep" };
        exit.Items.AddRange(new object[] { "ask me", "close it", "leave it open" });
        exit.SelectedIndex = Math.Max(0, Array.IndexOf(keys, o["on_exit"]));
        var again = new CheckBox { Bounds = new Rectangle(20, 88, 390, 24), Text = "Ask me again which commander I play with" };
        var good = new Button { Bounds = new Rectangle(214, 144, 94, 30), Text = "Save", DialogResult = DialogResult.OK };
        Controls.AddRange(new Control[] { new Label { Bounds = new Rectangle(18, 16, 390, 22), Text = "When I leave the game, if this program opened the server:" }, exit, again, good,
            new Button { Bounds = new Rectangle(316, 144, 94, 30), Text = "Cancel", DialogResult = DialogResult.Cancel } });
        AcceptButton = good;
        Program.Scale(this);
        good.Click += (s, e) => { o.Set("on_exit", keys[exit.SelectedIndex]); if (again.Checked) o.Set("account", ""); };
    }
}

/// <summary>The first time nobody has said who plays: it is chosen among the server's commanders, or a new one begins.</summary>
class AccountDialog : Form
{
    readonly ListBox list = new ListBox { Bounds = new Rectangle(20, 44, 390, 84), IntegralHeight = false };
    public int Which { get { return list.SelectedIndex; } }

    public AccountDialog(IList<string> commanders)
    {
        Text = "Azur Lane: who plays?"; Icon = Program.Icon; Font = new Font("Segoe UI", 9.5f);
        ClientSize = new Size(430, 248); FormBorderStyle = FormBorderStyle.FixedDialog; MaximizeBox = MinimizeBox = false; StartPosition = FormStartPosition.CenterScreen;
        list.Items.AddRange(commanders.ToArray<object>());
        list.Items.Add("A new commander");
        list.SelectedIndex = 0;
        var good = new Button { Bounds = new Rectangle(214, 202, 94, 30), Text = "Play", DialogResult = DialogResult.OK };
        Controls.AddRange(new Control[] { new Label { Bounds = new Rectangle(18, 16, 390, 24), Text = commanders.Count == 0 ? "This server has no commanders yet:" : "The server's commanders:" }, list, good,
            new Label { Bounds = new Rectangle(18, 138, 394, 58), ForeColor = SystemColors.GrayText, Text = "The game signs in by the number of the account, without a password. It is kept in user\\launcher.txt; to change it, Options. A new commander chooses their name in the game." },
            new Button { Bounds = new Rectangle(316, 202, 94, 30), Text = "Cancel", DialogResult = DialogResult.Cancel } });
        AcceptButton = good;
        Program.Scale(this);
    }
}

static class Program
{
    public static readonly Icon Icon = new Icon(typeof(Program).Assembly.GetManifestResourceStream("icon"));
    static string root, game, serverFolder, note = "";
    // what the game ends with: open it again, and there was already one
    const int Reopen = 42, Repeated = 75;
    // measured: from 185 letters the art of the rotation can't be written, and from 202 Unity says "Failed to load mono"
    const int LongestPath = 180;
    const long LeastRoom = 2L << 30;
    static bool quiet;  // --quiet: the notices go to the log, and it ends with 1
    static WaitWindow wait;

    /// <summary>The sizes of the windows are in pixels at 100 %: with the screen at 125 or 150 % they grow like the letters. At the end, with everything in place.</summary>
    public static void Scale(Form f) { f.AutoScaleDimensions = new SizeF(96, 96); f.AutoScaleMode = AutoScaleMode.Dpi; }

    [STAThread]
    static int Main(string[] a)
    {
        // compiled without saying for which .NET, it doesn't read icons with a PNG inside, and shows noise. Only this, and not the
        // version, which would change the paths, the accessibility and the drawing too
        AppContext.SetSwitch("Switch.System.Drawing.DontSupportPngFramesInIcons", false);
        Application.EnableVisualStyles();
        root = AppDomain.CurrentDomain.BaseDirectory.TrimEnd('\\');
        int i = Array.IndexOf(a, "--game");
        game = Path.GetFullPath(i >= 0 && i + 1 < a.Length ? a[i + 1] : Path.Combine(root, "game"));
        quiet = a.Contains("--quiet");

        using (var one = new Mutex(false, "AzurLane-" + game.ToLowerInvariant().Replace('\\', '/')))
        {
            // another double click: if the game is open, to the front; if it is closing, it is waited for
            for (int n = 0; ; n++)
            {
                bool turn;
                try { turn = one.WaitOne(n == 0 ? 0 : 500); } catch (AbandonedMutexException) { turn = true; }
                var open = Running();
                if (turn && open == null) break;
                if (open != null && HasWindow(open)) { Native.ToFront(open.MainWindowHandle); return 0; }
                if (n > 240) return 0;
                if (turn) Thread.Sleep(500);
            }
            try
            {
                if (game.Length > LongestPath)
                    throw new Notice("The game's folder is too deep: its path has " + game.Length + " letters, and it can have " + LongestPath + ". Move the whole installation somewhere shorter, for example C:\\AzurLane, and open it again.\n\n" + game);
                if (!File.Exists(game + @"\AzurLane.exe")) throw new Notice("The game is not in " + game + ". It has to be installed first: INSTALL.md says how, and \"setup check\" what is missing.");
                Log.Open(game);
                var o = new Options(game + @"\user\launcher.txt");
                if (a.Contains("--options") && new OptionsDialog(o).ShowDialog() != DialogResult.OK) return 0;
                return Play(o);
            }
            catch (Exception e)
            {
                bool notice = e is Notice;
                Log.Write((notice ? "notice: " : "FAILURE: ") + (notice ? e.Message : e.ToString()));
                if (!quiet) MessageBox.Show(notice ? e.Message : "Something went wrong:\n\n" + e.Message + "\n\nThe details are in " + game + @"\user\logs\launcher.txt", "Azur Lane", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return 1;
            }
        }
    }

    /// <summary>The game of this folder, if it is already open.</summary>
    static Process Running()
    {
        foreach (var p in Process.GetProcessesByName("AzurLane"))
            try { if (string.Equals(p.MainModule.FileName, game + @"\AzurLane.exe", StringComparison.OrdinalIgnoreCase)) return p; }
            catch (System.ComponentModel.Win32Exception) { }
            catch (InvalidOperationException) { }
        return null;
    }

    static int Play(Options o)
    {
        var clock = Stopwatch.StartNew();
        Server server = null;
        Process p = null;
        wait = new WaitWindow();
        var work = Task.Run(() =>
        {
            SpinWait.SpinUntil(() => wait.IsHandleCreated);
            server = new Server(o.Port, root, game, o["server"].Trim('"'));
            serverFolder = server.Folder;
            p = Prepare(o, server);
            // the waiting window goes when the game's appears
            for (int k = 0; k < 600 && !p.HasExited && !HasWindow(p); k++) Thread.Sleep(100);
        });
        work.ContinueWith(t => wait.Invoke((Action)(() => { wait.Over = true; wait.Close(); })));
        Application.Run(wait);
        if (work.IsFaulted) { var e = work.Exception.InnerException; if (server != null) GiveBack(o, server); if (e is OperationCanceledException) return Choose(o); throw e; }

        Log.Write("game open (" + p.Id + ") after " + clock.ElapsedMilliseconds / 1000.0 + " s, port " + server.Port);
        // without a window and without ending: it hung on its way out
        bool cut = false;
        for (int without = 0; !p.WaitForExit(1000); )
        {
            without = HasWindow(p) ? 0 : without + 1;
            if (without != 40) continue;
            Log.Write("the game closed its window and didn't end: it is stopped");
            try { p.Kill(); cut = true; } catch (InvalidOperationException) { } catch (System.ComponentModel.Win32Exception) { }  // it just ended
        }
        int code = p.ExitCode;
        Log.Write("game closed, code " + code + ", " + (int)clock.Elapsed.TotalMinutes + " min");
        if (code == Reopen) { Log.Open(game); return Play(o); }
        var dump = Log.Crashes(game).FirstOrDefault(d => d.LastWriteTime > p.StartTime);
        if (cut && dump == null) code = 0;  // the person who plays had closed it
        if (code == Repeated) { GiveBack(o, server); throw new Notice("There is already a game open with these settings."); }
        if (code != 0)
        {
            // Windows restarts the graphics card when the PC runs out of memory, and any game crashes there: it offers to go on
            string what = "The game closed by itself (" + code + "). What you played is in the server: it isn't lost.\n\nIf there are many programs open, closing some helps.\n\nThe log is in "
                + game + @"\log.txt" + (dump == null ? "" : " and the dump in " + dump.FullName);
            Log.Write("notice: " + what);
            if (!quiet && MessageBox.Show(what + "\n\nOpen it again?", "Azur Lane", MessageBoxButtons.YesNo, MessageBoxIcon.Warning, MessageBoxDefaultButton.Button1, MessageBoxOptions.DefaultDesktopOnly) == DialogResult.Yes)
            {
                Log.Write("it is opened again");
                Log.Open(game);
                return Play(o);
            }
        }
        GiveBack(o, server);
        return code == 0 ? 0 : 1;
    }

    /// <summary>Asking a program that just ended for its window is an error in .NET.</summary>
    static bool HasWindow(Process p)
    {
        try { p.Refresh(); return p.MainWindowHandle != IntPtr.Zero; } catch (InvalidOperationException) { return false; }
    }

    /// <summary>The wait was cut: either it ends, or options are chosen and it starts over.</summary>
    static int Choose(Options o)
    {
        if (wait.Cancelled) return 0;
        new OptionsDialog(o).ShowDialog();
        return Play(o);
    }

    /// <summary>What prepare.py is saying, in the window.</summary>
    static void Tell(string x)
    {
        if (x.StartsWith("* ")) wait.Say(x.Substring(2));
        if (x.StartsWith("! ")) note = " " + x.Substring(2);  // it doesn't stop anything: it stays said until the game appears
        var m = Regex.Match(x, @" (\d+)/(\d+), .* (\d+) min left");  // bundles.py
        if (m.Success && m.Groups[3].Value != "0") wait.Say("Converting the game's files: " + 100 * long.Parse(m.Groups[1].Value) / long.Parse(m.Groups[2].Value) + " %, " + m.Groups[3].Value + " minutes left. You can cancel, and go on another day.");
    }

    static bool Cut { get { return wait.Cancelled || wait.WantsOptions; } }

    static void GoOn() { if (Cut) throw new OperationCanceledException(); }

    /// <summary>The Python of the release; without it, the one the installation was made with (bin\python.txt).</summary>
    static string Python()
    {
        string own = root + @"\bin\python\python.exe", said = root + @"\bin\python.txt";
        if (File.Exists(own)) return own;
        if (File.Exists(said) && File.Exists(said = File.ReadAllText(said).Trim())) return said;
        throw new Notice("Python is not where it was when the game was installed. Run \"setup build\" again, in " + root + ".");
    }

    static string PrepareScript(string what, Action<string> each, out int code)
    {
        return Run(Python(), "-I -B -u \"" + root + "\\tools\\prepare.py\" " + what + " --game \"" + game + "\"", root, each, out code);
    }

    static Process Prepare(Options o, Server server)
    {
        wait.Say("Checking...");
        note = "";
        Warmup.Start(game);
        string account = o["account"];
        bool choose = account == "" && !quiet;
        if (account == "" && quiet) throw new Notice("Nobody has said who plays: the line account= of\n" + game + "\\user\\launcher.txt\n\nHow to write it is in INSTALL.md.");
        uint number;  // with one it doesn't understand, the game waits at the title without saying anything
        if (!choose && (account[0] == '#' ? !uint.TryParse(account.Substring(1), out number) : account.IndexOf(':') < 1))
            throw new Notice("The account is not understood: account=" + account.Split(':')[0] + "\n\nIt is #<number> or user:password, in " + game + "\\user\\launcher.txt.");
        var disk = new DriveInfo(Path.GetPathRoot(game));
        if (disk.AvailableFreeSpace < LeastRoom)
            throw new Notice("There is little room on the disk " + disk.Name.TrimEnd('\\') + " " + (disk.AvailableFreeSpace / 1073741824.0).ToString("0.0") + " GB, and " + LeastRoom / 1073741824 + " GB are needed. Make room and open the game again.");
        if (!Vulkan.Works()) throw new Notice("The graphics card has no Vulkan, and the game needs it. Install the driver from its maker's page (AMD, NVIDIA or Intel).");
        GoOn();

        int code;
        if (server.Port != 80)
        {
            string says = PrepareScript("ports " + server.Port, null, out code);
            if (code != 0) throw new Notice("The server's ports could not be changed.\n\n" + says.Trim().Split('\n').Last());
        }
        // the server takes a few seconds to start: at the same time as the rest
        var opening = Task.Run(() => server.Open(wait.Say));
        try
        {
            string says = PrepareScript("files", Tell, out code);
            GoOn();
            if (code != 0) throw new Notice("The game's files could not be brought up to date.\n\n" + says.Trim().Split('\n').Last());
        }
        finally { Task.WaitAny(opening); }
        opening.GetAwaiter().GetResult();
        GoOn();
        string other = server.StillPlaying();
        if (other != "") throw new Notice(other + " is already playing from somewhere else (an emulator?). Close it there and open the game again: two at a time would write over each other's progress.");

        if (choose)
        {
            var all = server.Commanders();
            if (all == null) throw new Notice("The server doesn't say which commanders it has. Close it and open the game again.\n\nThe account can also be written by hand: the line account= of\n" + game + "\\user\\launcher.txt");
            wait.Invoke((Action)(() =>
            {
                using (var d = new AccountDialog(all.Select(x => x.Value).ToList()))
                    if (d.ShowDialog(wait) != DialogResult.OK || d.Which < 0) wait.Cancelled = true;
                    else account = d.Which < all.Count ? all[d.Which].Key : NewAccount(all.Select(x => x.Key));
            }));
            GoOn();
            o.Set("account", account);
        }

        Rest();
        wait.Say("Opening the game..." + note);
        File.WriteAllText(game + @"\server.txt", "127.0.0.1:" + server.Port);
        File.WriteAllText(game + @"\account.txt", account);
        Directory.CreateDirectory(game + @"\user\temp");
        string arg = "-force-vulkan -logFile \"" + game + "\\log.txt\"";
        // the engine remembers its size; only the first time it has to be given one
        string preferences = game + @"\user\preferences.txt";
        if (!File.Exists(preferences) || !File.ReadAllText(preferences).Contains("Screenmanager Resolution Width_")) arg += " -screen-fullscreen 0 -screen-width 1600 -screen-height 900";
        var i = new ProcessStartInfo(game + @"\AzurLane.exe", arg) { WorkingDirectory = game, UseShellExecute = false };
        i.EnvironmentVariables["TMP"] = i.EnvironmentVariables["TEMP"] = game + @"\user\temp";
        return Process.Start(i);
    }

    /// <summary>A number no commander of the server has. The server makes the commander the first time it signs in.</summary>
    static string NewAccount(IEnumerable<string> taken)
    {
        var random = new Random();
        string r;
        do r = "#" + random.Next(100000000, int.MaxValue); while (taken.Contains(r));
        return r;
    }

    /// <summary>
    /// A minute since the last crash. If it was the graphics card, Windows restarted it; at the sixth time in a minute it
    /// gives a blue screen, and opening again at once is one more.
    /// </summary>
    static void Rest()
    {
        var crash = Log.Crashes(game).FirstOrDefault();
        for (bool said = false; crash != null; Thread.Sleep(200))
        {
            double left = 60 - (DateTime.Now - crash.LastWriteTime).TotalSeconds;
            if (left <= 0 || left > 60) return;  // more than 60: the clock was set back
            if (!said) Log.Write("the game has just crashed: waiting " + (int)left + " s");
            said = true;
            wait.Say("The game has just crashed. Letting the graphics card rest: " + (int)Math.Ceiling(left) + " seconds left.");
            GoOn();
        }
    }

    /// <summary>Leaves the server as it was: if this program opened it, it closes it or asks.</summary>
    static void GiveBack(Options o, Server server)
    {
        if (!server.Mine) return;
        string other = server.StillPlaying();
        if (other != "") { Log.Write("server: it stays open, " + other + " is playing"); return; }
        string what = o["on_exit", "ask"];
        if (what == "ask" && !quiet)
            what = MessageBox.Show("This program opened the server. Close it?\n\n(It can be chosen for good in Options.)", "Azur Lane", MessageBoxButtons.YesNo, MessageBoxIcon.Question) == DialogResult.Yes ? "close" : "keep";
        Log.Write("server: " + what);
        if (what != "keep") server.Close();
    }

    /// <summary>Runs a program without a window and returns what it wrote. If the wait is cut, it and what it opened are stopped.</summary>
    static string Run(string what, string with, string where, Action<string> each, out int code)
    {
        var i = new ProcessStartInfo(what, with) { WorkingDirectory = where, UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true };
        i.StandardOutputEncoding = i.StandardErrorEncoding = Encoding.UTF8;
        i.EnvironmentVariables["PYTHONIOENCODING"] = "utf-8";
        i.EnvironmentVariables["NATIVE_SERVER"] = serverFolder;  // tools\paths.py: the same server for everything
        var s = new StringBuilder();
        using (var family = new Family())
        using (var p = new Process { StartInfo = i })
        {
            DataReceivedEventHandler read = (x, e) => { if (e.Data == null) return; lock (s) s.AppendLine(e.Data); if (each != null) each(e.Data); };
            p.OutputDataReceived += read; p.ErrorDataReceived += read;
            p.Start();
            family.Add(p);
            p.BeginOutputReadLine(); p.BeginErrorReadLine();
            // converting everything takes hours the first time: it can be cut, and goes on from there the next
            while (!p.WaitForExit(200)) if (Cut) family.Stop();
            p.WaitForExit();
            code = p.ExitCode;
        }
        Log.Write(Path.GetFileName(what) + " " + with + "\r\n    " + s.ToString().Trim().Replace("\n", "\n    "));
        return s.ToString();
    }
}
