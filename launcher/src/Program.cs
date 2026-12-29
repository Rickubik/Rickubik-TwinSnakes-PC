// MGSTT 2.1 - installer and launcher (one source; the exe's name picks the mode: Instalar-*.exe = installer).
// Drawn entirely by the program (GDI+), animated backdrop at half resolution, no game art embedded: the cover and the
// rest come from the player's own installation. Command line: --selftest | --verify-layout <folder> |
// --install-local <destination> <disc1> <disc2>
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using System.Windows.Forms;

[assembly:AssemblyTitle("MGSTT 2.1")]
[assembly:AssemblyProduct("MGSTT 2.1 - RICKUBIK")]
[assembly:AssemblyCompany("RICKUBIK")]
[assembly:AssemblyCopyright("RICKUBIK")]
[assembly:AssemblyVersion("2.1.15.0")]
[assembly:AssemblyFileVersion("2.1.15.0")]

static partial class Program
{
    [DllImport("user32.dll")]
    static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")]
    static extern bool ShowWindow(IntPtr h, int cmd);
    [DllImport("user32.dll")]
    static extern bool SetForegroundWindow(IntPtr h);

    public static void LogError(Exception e)
    {
        try
        {
            File.AppendAllText(Path.Combine(Path.GetTempPath(), "mgstt-launcher-error.txt"),
                               DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss") + " " + e + "\r\n\r\n");
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
    }

    [STAThread]
    static int Main(string[] args)
    {
        try
        {
            int? command = Command(args);
            if (command != null) return command.Value;
            // any error the window's events raise is written down (%TEMP%\mgstt-launcher-error.txt) instead of a dialog
            Application.SetUnhandledExceptionMode(UnhandledExceptionMode.CatchException);
            Application.ThreadException += (s2, e2) => LogError(e2.Exception);
            AppDomain.CurrentDomain.UnhandledException += (s2, e2) => LogError(e2.ExceptionObject as Exception);
            SetProcessDPIAware();
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            // MGSTT.exe --play: the game straight away, as the launcher's PLAY would start it
            if (args.Length == 1 && args[0] == "--play")
            {
                // (tests) MGSTT_OFFSCREEN=1: the game silent, small and in the background, as --launch-test starts it
                if (Env.On("MGSTT_OFFSCREEN")) Core.TestEnv = SilentGame();
                try
                {
                    Updater.Recover(Core.Root);
                    ContentUpdater.Recover(Core.Root);
                    using (Core.PlayDirect(Core.Root)) {}
                    return 0;
                }
                catch (Exception e)
                {
                    MessageBox.Show(Core.Friendly(e), "MGSTT 2.1");
                    return 2;
                }
            }
            // --report-bug (the game's menu): the problem report's window alone
            if (args.Length == 1 && args[0] == "--report-bug")
            {
                var inst = Core.VerifyLayout(Core.Root);
                Lang.Code = Lang.Saved(Core.Safe(Core.Root, inst.profile)) ?? "pt-br";
                Application.Run(new ReportWizard(Core.Root, inst, ReportWizard.From.Game,
                                                 LauncherVisual.StillIn(Core.Safe(Core.Root, inst.profile))));
                return 0;
            }
            // --uninstall (Installed apps, the launcher's button): the copy in the temp folder does it, so the folder can go;
            // --uninstall <folder>: that copy, the installer's window in its uninstall steps
            if (args.Length >= 1 && args[0] == "--uninstall")
            {
                string target = args.Length >= 2 ? args[1] : Core.Root;
                if (Uninstaller.InsideRoot(target))
                {
                    Uninstaller.StartFromTemp(target);
                    return 0;
                }
                Application.Run(new MainForm(true, target));
                return 0;
            }
            bool setup = Path.GetFileNameWithoutExtension(Application.ExecutablePath)
                             .StartsWith("Instalar", StringComparison.OrdinalIgnoreCase);
            // The visual launcher (LauncherVisual.cs); the installer keeps its own window. --old-launcher: the earlier one.
            if (setup || args.Contains("--old-launcher"))
                Application.Run(new MainForm(setup));
            else
            {
                // one launcher per installation: a second start brings the first to the front
                bool first;
                using (var one = new Mutex(
                           true, "Local\\MGSTT21-Launcher-" + Core.Root.ToLowerInvariant().GetHashCode().ToString("X8"),
                           out first))
                {
                    if (!first)
                    {
                        foreach (var q in Process.GetProcessesByName(
                                     Path.GetFileNameWithoutExtension(Application.ExecutablePath)))
                            if (q.Id != Process.GetCurrentProcess().Id && q.MainWindowHandle != IntPtr.Zero)
                            {
                                ShowWindow(q.MainWindowHandle, 9);
                                SetForegroundWindow(q.MainWindowHandle);
                            }
                        return 0;
                    }
                    try
                    {
                        // (an update the power cut short: before anything is read)
                        Updater.Recover(Core.Root);
                        ContentUpdater.Recover(Core.Root);
                    }
                    catch (Exception e)
                    {
                        LogError(e);
                    }
                    Application.Run(new LauncherVisual(args.Length == 1 && args[0] == "--preview"));
                }
            }
            return 0;
        }
        catch (Exception e)
        {
            if (args.Length > 0)
            {
                Console.Error.WriteLine(e.GetBaseException().Message);
                return 2;
            }
            MessageBox.Show(e.Message, "MGSTT 2.1");
            return 2;
        }
    }
}
