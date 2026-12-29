// Every page of the launcher and of the installer in the eight languages, drawn off the screen from an installation made
// here: no text is wider, or taller, than the room it has, and none is left in Portuguese (launcher/src/TextFit.cs).
using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Windows.Forms;

class WindowsTest
{
    static int checks, failures;
    const BindingFlags Any = BindingFlags.Instance | BindingFlags.NonPublic | BindingFlags.Public;
    static void Set(object o, string field, object value) => o.GetType().GetField(field, Any).SetValue(o, value);
    static object Call(object o, string method, params object[] a) => o.GetType().GetMethod(method, Any).Invoke(o, a);
    static void Is(bool ok, string what)
    {
        checks++;
        if (ok) return;
        failures++;
        Console.WriteLine("FAIL " + what);
    }
    static void Clear()
    {
        TextFit.Cut.Clear();
        TextFit.Drawn.Clear();
    }

    // one page as it was just drawn: at least so many texts, and what is wrong with each
    static void Page(string what, string code, int least)
    {
        Is(TextFit.Drawn.Count >= least, what + ": " + TextFit.Drawn.Count + " texts were drawn");
        foreach (string s in TextFit.Drawn)
        {
            string line = s.Replace("\n", " / ");
            Is(!TextFit.Cut.Contains(s), what + ": cut: " + line);
            // (none of the other seven languages writes these two)
            Is(code == "pt-br" || s == Lang.Names[0] || s.IndexOfAny("\u00E3\u00F5\u00C3\u00D5".ToCharArray()) < 0,
               what + ": left in Portuguese: " + line);
        }
        Clear();
    }
    static void Draw(Form f, string png)
    {
        using (var m = new Bitmap(f.Width, f.Height))
        {
            f.DrawToBitmap(m, new Rectangle(Point.Empty, f.Size));
            if (png != null) m.Save(png);
        }
    }

    // beside this program, where the launcher looks for its own
    static void Install()
    {
        string root = Core.Root;
        foreach (string d in new[] { "bin", "Discs", "Data\\Config", "Profile", "payload" })
            Directory.CreateDirectory(Path.Combine(root, d));
        foreach (string f in new[] { "bin\\MGSTT.exe", "Discs\\1.iso", "Discs\\2.iso",
                                     "Data\\Config\\gamecontrollerdb.saved.txt", "Profile\\settings.ini" })
            File.WriteAllText(Path.Combine(root, f), "");
        File.WriteAllText(
            Path.Combine(root, "installation.json"),
            "{\"version\":\"2.1\",\"region\":\"USA\",\"exe\":\"bin/MGSTT.exe\",\"disc1\":\"Discs/1.iso\"," +
                "\"disc2\":\"Discs/2.iso\",\"profile\":\"Profile\"}");
        File.WriteAllText(Path.Combine(root, "payload\\manifest.json"),
                          "{\"version\":\"2.1\",\"files\":[],\"discs\":[]}");
    }

    [STAThread]
    static int Main(string[] args)
    {
        // (off the screen, without the focus, a sound or the network)
        foreach (string key in new[] { "MGSTT_OFFSCREEN=1", "MGSTT_UPDATE=0", "MGSTT_UI_LANG=en" })
            Environment.SetEnvironmentVariable(key.Split('=')[0], key.Split('=')[1]);
        string shots = args.Length > 1 ? args[1] : null;  // (a folder: the pictures too)
        Directory.CreateDirectory(args[0]);
        Install();
        string Shot(string name) => shots == null ? null : Path.Combine(shots, name + ".png");
        using (var f = new LauncherVisual(false))
        {
            f.Location = new Point(-6000, -6000);  // (before it is shown: never on the player's screen)
            f.ShowInTaskbar = false;
            f.Show();
            TextFit.Columns = new float[] { 262, 716, 1120 };  // (the sidebar, the page, the game's case)
            foreach (string code in Lang.Codes)
                foreach (int page in new[] { 0, 2, 7, 1, 3, 4, 5, 6 })
                {
                    Call(f, "PickLocale",
                         Array.IndexOf((string[])f.GetType().GetField("codes", Any).GetValue(f), code));
                    Set(f, "preferences", page == 1 || page >= 3 && page <= 6);
                    Set(f, "section", page);
                    Call(f, "RefreshSection");
                    Application.DoEvents();
                    Clear();
                    Draw(f, Shot("launcher-" + code + "-" + page));
                    Page("launcher, " + code + ", page " + page, code, 12);
                }
            // the longest the bar at the bottom has to say: what went wrong, and what to do
            foreach (string code in Lang.Codes)
                foreach (Exception e in new Exception[] { new UnauthorizedAccessException(),
                                                          new System.Net.WebException(),
                                                          new IOException("", unchecked((int)0x80070020)),
                                                          new IOException("", unchecked((int)0x80070070)) })
                {
                    Call(f, "PickLocale", Array.IndexOf(Lang.Codes, code));
                    Set(f, "message", Lang.S("atualização não aplicada: ") + Core.Friendly(e));
                    Clear();
                    Draw(f, Shot("launcher-" + code + "-" + e.GetType().Name + (e.HResult & 0xFF)));
                    Page("launcher, " + code + ", " + e.GetType().Name, code, 12);
                }
        }
        TextFit.Columns = new float[] { 590, 1086 };  // (the title, the panel)
        foreach (string code in Lang.Codes)
            foreach (string step in new[] { "", "progress", "done" })
            {
                Environment.SetEnvironmentVariable("MGSTT_UI_LANG", code);
                using (var f = new MainForm(true))
                    f.Snapshot(Shot("installer-" + code + "-" + step) ?? Path.Combine(args[0], "page.png"), 30,
                               step == "" ? new string[0] : new[] { step });
                Page("installer, " + code + ", " + step, code, 10);
            }
        Console.WriteLine(checks + " checks, " + failures + " fail");
        return failures > 0 ? 1 : 0;
    }
}
