// A game that is only its window: it stays open for as long as hold.txt says, and ends with the code of exit.txt.
using System;
using System.IO;
using System.Windows.Forms;

static class FakeGame
{
    [STAThread]
    static int Main(string[] a)
    {
        string here = AppDomain.CurrentDomain.BaseDirectory;
        File.AppendAllText(here + "opened.txt", File.ReadAllText(here + "server.txt") + " " + File.ReadAllText(here + "account.txt") + " " + string.Join(" ", a) + "\r\n");
        var f = new Form { Text = "game", ShowInTaskbar = false, Width = 200, Height = 80 };
        var t = new Timer { Interval = File.Exists(here + "hold.txt") ? int.Parse(File.ReadAllText(here + "hold.txt")) : 300 };
        t.Tick += (s, e) => f.Close();
        t.Start();
        Application.Run(f);
        string code = here + "exit.txt";
        int r = File.Exists(code) ? int.Parse(File.ReadAllText(code)) : 0;
        File.Delete(code);
        return r;
    }
}
