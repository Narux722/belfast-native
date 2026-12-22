// What has to be asked of Windows directly.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using Microsoft.Win32.SafeHandles;

/// <summary>A process that is held: it can end, but its number stays its own.</summary>
class Child : IDisposable
{
    [DllImport("kernel32.dll")] static extern int WaitForSingleObject(IntPtr h, int ms);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);
    readonly IntPtr handle;
    public readonly int Id;
    public Child(IntPtr h, int id) { handle = h; Id = id; }
    public bool Ended { get { return WaitForSingleObject(handle, 0) == 0; } }
    public void Dispose() { CloseHandle(handle); }
}

/// <summary>
/// A program and all the ones it opens, to stop them together. By its job and not by the number of the parent, which Windows
/// gives again: looking for "its children" that way can find somebody else's program.
/// </summary>
class Family : IDisposable
{
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)] static extern IntPtr CreateJobObject(IntPtr a, string name);
    [DllImport("kernel32.dll")] static extern bool SetInformationJobObject(IntPtr j, int what, ref Limits l, int size);
    [DllImport("kernel32.dll")] static extern bool AssignProcessToJobObject(IntPtr j, IntPtr p);
    [DllImport("kernel32.dll")] static extern bool TerminateJobObject(IntPtr j, uint code);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);
    [StructLayout(LayoutKind.Sequential)]
    struct Limits
    {
        public long t1, t2; public int Flags; public UIntPtr s1, s2; public int n; public UIntPtr a; public int p, c;
        public ulong i1, i2, i3, i4, i5, i6; public UIntPtr m1, m2, m3, m4;
    }
    readonly IntPtr job = CreateJobObject(IntPtr.Zero, null);

    public Family()
    {
        var l = new Limits { Flags = 0x2000 };  // when this program ends, however it ends, so do they
        SetInformationJobObject(job, 9, ref l, Marshal.SizeOf(l));
    }

    public void Add(Process p) { AssignProcessToJobObject(job, p.Handle); }
    public void Stop() { TerminateJobObject(job, 1); }
    public void Dispose() { CloseHandle(job); }
}

static class Net
{
    [DllImport("iphlpapi.dll")] static extern int GetExtendedTcpTable(byte[] t, ref int n, bool order, int family, int kind, int r);

    /// <summary>
    /// The process that listens on that port of 127.0.0.1, or 0. Without one, the one that listens on every address, unless
    /// the exact one is asked for: that one almost never keeps another from taking 127.0.0.1.
    /// </summary>
    public static int OwnerOf(int port, bool exact = false)
    {
        int n = 0, any = 0;
        GetExtendedTcpTable(null, ref n, false, 2, 3, 0);
        var t = new byte[n += 4096];
        if (GetExtendedTcpTable(t, ref n, false, 2, 3, 0) != 0) return 0;
        for (int i = 0, o = 4; i < BitConverter.ToInt32(t, 0); i++, o += 24)
            if ((t[o + 8] << 8 | t[o + 9]) == port)
            {
                if (t[o + 4] == 127) return BitConverter.ToInt32(t, o + 20);
                if (t[o + 4] == 0) any = BitConverter.ToInt32(t, o + 20);
            }
        return exact ? 0 : any;
    }
}

static class Vulkan
{
    [StructLayout(LayoutKind.Sequential)] struct Create { public int type; public IntPtr next; public int f; public IntPtr app; public int layers; public IntPtr l; public int ext; public IntPtr e; }
    [DllImport("vulkan-1.dll")] static extern int vkCreateInstance(ref Create c, IntPtr a, out IntPtr i);
    [DllImport("vulkan-1.dll")] static extern int vkEnumeratePhysicalDevices(IntPtr i, ref int n, IntPtr d);
    [DllImport("vulkan-1.dll")] static extern void vkDestroyInstance(IntPtr i, IntPtr a);

    public static bool Works()
    {
        try
        {
            var c = new Create { type = 1 }; IntPtr i; int n = 0;
            if (vkCreateInstance(ref c, IntPtr.Zero, out i) != 0) return false;
            vkEnumeratePhysicalDevices(i, ref n, IntPtr.Zero);
            vkDestroyInstance(i, IntPtr.Zero);
            return n > 0;
        }
        catch (DllNotFoundException) { return false; }
    }
}

static class Native
{
    [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] static extern bool ShowWindow(IntPtr h, int c);
    [DllImport("user32.dll")] static extern bool IsIconic(IntPtr h);

    public static void ToFront(IntPtr window)
    {
        if (IsIconic(window)) ShowWindow(window, 9);
        SetForegroundWindow(window);
    }

    // ---- which program and which file

    [DllImport("kernel32.dll", SetLastError = true)] static extern IntPtr OpenProcess(int access, bool inherit, int id);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)] static extern bool QueryFullProcessImageName(IntPtr p, int f, StringBuilder s, ref int n);
    [DllImport("kernel32.dll")] static extern bool GetProcessTimes(IntPtr p, out long created, out long ended, out long kernel, out long user);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);
    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern SafeFileHandle CreateFile(string n, uint access, int share, IntPtr s, int how, int flags, IntPtr t);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)] static extern int GetFinalPathNameByHandle(SafeFileHandle h, StringBuilder s, int n, int f);
    [DllImport("kernel32.dll")] static extern bool GetFileInformationByHandle(SafeFileHandle h, int[] info);
    const int Ask = 0x1000, Wait = 0x100000;

    /// <summary>That process, held, or null.</summary>
    public static Child Hold(int id)
    {
        IntPtr h = id == 0 ? IntPtr.Zero : OpenProcess(Ask | Wait, false, id);
        return h == IntPtr.Zero ? null : new Child(h, id);
    }

    /// <summary>The file of the program of a process, or "" if Windows doesn't say.</summary>
    public static string ProgramOf(int id)
    {
        IntPtr h = OpenProcess(Ask, false, id);
        if (h == IntPtr.Zero) return "";
        var s = new StringBuilder(32768);
        int n = s.Capacity;
        bool good = QueryFullProcessImageName(h, 0, s, ref n);
        CloseHandle(h);
        return good ? s.ToString() : "";
    }

    public static long CreatedAt(int id)
    {
        IntPtr h = OpenProcess(Ask, false, id);
        if (h == IntPtr.Zero) return 0;
        long created, x;
        GetProcessTimes(h, out created, out x, out x, out x);
        CloseHandle(h);
        return created;
    }

    static SafeFileHandle Look(string f) { return CreateFile(f, 0, 7, IntPtr.Zero, 3, 0x02000000 /* also folders */, IntPtr.Zero); }

    /// <summary>Where a file or folder really is, past the links, or "" if it isn't there.</summary>
    public static string RealPath(string f)
    {
        using (var h = Look(f))
        {
            if (h.IsInvalid) return "";
            var s = new StringBuilder(32768);
            if (GetFinalPathNameByHandle(h, s, s.Capacity, 0) == 0) return "";
            string r = s.ToString();
            return r.StartsWith(@"\\?\UNC\") ? @"\\" + r.Substring(8) : r.StartsWith(@"\\?\") ? r.Substring(4) : r;
        }
    }

    /// <summary>How many names a file has; 0 if it isn't there.</summary>
    public static int Links(string f)
    {
        using (var h = Look(f))
        {
            var info = new int[13];
            return !h.IsInvalid && GetFileInformationByHandle(h, info) ? info[10] : 0;
        }
    }

    // ---- programs with a console of their own

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct StartInfo { public int cb; public string r, desktop, title; public int x, y, w, h, cx, cy, fill, flags; public short show, cb2; public IntPtr r2, i, o, e; }
    [StructLayout(LayoutKind.Sequential)] struct Made { public IntPtr p, h; public int id, thread; }
    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern bool CreateProcess(string a, StringBuilder c, IntPtr p, IntPtr h, bool inherit, int f, string env, string dir, ref StartInfo i, out Made r);
    delegate bool Handler(int what);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool FreeConsole();
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool AttachConsole(int id);
    [DllImport("kernel32.dll")] static extern bool GenerateConsoleCtrlEvent(int what, int group);
    [DllImport("kernel32.dll")] static extern bool SetConsoleCtrlHandler(Handler h, bool add);
    [DllImport("kernel32.dll")] static extern int GetConsoleProcessList(int[] ids, int n);
    [DllImport("kernel32.dll")] static extern bool GetConsoleMode(SafeFileHandle h, out int m);
    [DllImport("kernel32.dll")] static extern bool SetConsoleMode(SafeFileHandle h, int m);

    public static Child StartInConsole(ProcessStartInfo p, string title)
    {
        var env = new StringBuilder();
        foreach (string k in p.EnvironmentVariables.Keys.Cast<string>().OrderBy(k => k, StringComparer.OrdinalIgnoreCase)) env.Append(k + "=" + p.EnvironmentVariables[k] + "\0");
        var i = new StartInfo { title = title, flags = 1 /* STARTF_USESHOWWINDOW */, show = 7 /* minimized, without taking the focus */ };
        i.cb = Marshal.SizeOf(i);
        Made m;
        const int NewConsole = 0x10, Unicode = 0x400;
        if (!CreateProcess(p.FileName, new StringBuilder("\"" + p.FileName + "\" " + p.Arguments), IntPtr.Zero, IntPtr.Zero, false, NewConsole | Unicode, env + "\0", p.WorkingDirectory, ref i, out m))
            throw new Win32Exception();
        CloseHandle(m.h);
        return new Child(m.p, m.id);
    }

    static readonly AutoResetEvent heard = new AutoResetEvent(false);
    static readonly Handler deaf = what => { heard.Set(); return true; };

    /// <summary>
    /// Ctrl-Break in the console of that process, as if it were pressed in its window: the server closes in order. Everything in
    /// that console hears it, so if there is a program in it that isn't `ours`, it isn't pressed.
    /// </summary>
    public static bool Break(int id, Func<int, bool> ours)
    {
        FreeConsole();
        if (!AttachConsole(id)) return false;
        try
        {
            var there = new int[64];
            int n = GetConsoleProcessList(there, there.Length), me = Process.GetCurrentProcess().Id;
            if (n == 0 || n > there.Length || there.Take(n).Any(x => x != me && !ours(x))) return false;
            SetConsoleCtrlHandler(deaf, true);  // this program is in that console too, for a moment
            heard.Reset();
            if (!GenerateConsoleCtrlEvent(1, 0)) return false;
            heard.WaitOne(5000);
            return true;
        }
        finally { FreeConsole(); }
    }

    /// <summary>
    /// Takes the selection with the mouse (QuickEdit) away from the console of a process: with it, a click inside the window
    /// freezes everything the program wants to write, and with that the whole server.
    /// </summary>
    public static void NoSelection(int id)
    {
        FreeConsole();
        if (!AttachConsole(id)) return;
        using (var h = CreateFile("CONIN$", 0xC0000000, 3, IntPtr.Zero, 3, 0, IntPtr.Zero))
        {
            int m;
            if (GetConsoleMode(h, out m)) SetConsoleMode(h, (m | 0x80) & ~0x40);  // ENABLE_EXTENDED_FLAGS, without ENABLE_QUICK_EDIT_MODE
        }
        FreeConsole();
    }
}
