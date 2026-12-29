// An install that cannot go on (Core.Install.cs): no room, a full disk halfway, a folder that cannot be written, a file in
// use. Each says which (the code and the plain words), leaves nothing behind and touches nothing of an older version or of
// the player's; the next try, with the trouble over, installs it whole. The package and the two discs are made here.
// The full disk is Windows' own error, and nothing is filled: while disc 1 is copied, disc 2 becomes a file with no bytes in
// it (sparse) and longer than the free space, and its copy asks for that place.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Security.AccessControl;
using System.Security.Principal;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using Microsoft.Win32.SafeHandles;

static class InstallTest
{
    static int checks;
    static string work, d1, d2;
    static void Is(bool ok, string what)
    {
        if (!ok) throw new Exception("failed: " + what);
        checks++;
    }
    static string Of(params string[] parts) => Path.Combine(new[] { work }.Concat(parts).ToArray());

    // ---------- a small disc: the header, an empty program and one file ----------
    static void Put(byte[] d, int at, long v)
    {
        for (int i = 0; i < 4; i++) d[at + i] = (byte)(v >> (24 - 8 * i));
    }
    static void MakeDisc(string path, int number, int size)
    {
        var d = new byte[size];
        new Random(number).NextBytes(d);
        Array.Clear(d, 0, 0x4000);
        Encoding.ASCII.GetBytes("GGSEA4").CopyTo(d, 0);
        d[6] = (byte)number;
        Put(d, 0x1C, 0xC2339F3D);
        const int dol = 0x2600, fst = 0x2800;
        Put(d, 0x420, dol);
        Put(d, 0x424, fst);
        Put(d, 0x428, 0x100);
        d[fst] = 1;  // (the root: two entries, itself and the file)
        Put(d, fst + 8, 2);
        Put(d, fst + 12 + 4, 0x4000);
        Put(d, fst + 12 + 8, 0x1000);
        Encoding.ASCII.GetBytes("a.dat").CopyTo(d, fst + 24);
        File.WriteAllBytes(path, d);
    }

    // ---------- the package beside this program, where the installer looks for it ----------
    static readonly string payload = Path.Combine(Core.Root, "payload");
    static readonly Dictionary<string, byte[]> program = new Dictionary<string, byte[]> {
        ["MGSTT.exe"] = Encoding.ASCII.GetBytes("the launcher"),
        ["bin/mgstt_GGSEA4.exe"] = Encoding.ASCII.GetBytes("the game"),
        ["Data/Config/gamecontrollerdb.saved.txt"] = Encoding.ASCII.GetBytes("pads"),
    };
    static void Package(long more = 0)
    {
        if (Directory.Exists(payload)) Directory.Delete(payload, true);
        var files = new List<FileEntry>();
        foreach (var f in program)
        {
            string p = Path.Combine(payload, f.Key);
            Directory.CreateDirectory(Path.GetDirectoryName(p));
            File.WriteAllBytes(p, f.Value);
            files.Add(new FileEntry { path = f.Key, sha256 = Hash.Of(f.Value), bytes = f.Value.Length });
        }
        if (more > 0) files.Add(new FileEntry { path = "bin/large.bin", sha256 = "", bytes = more });
        File.WriteAllText(Path.Combine(payload, "manifest.json"), Core.Json.Serialize(new Bundle {
            version = "2.1", status = "beta", files = files,
            discs = new List<DiscEntry> { new DiscEntry { region = "USA", id = "GGSEA4", exe = "bin/mgstt_GGSEA4.exe",
                                                          d1 = Hash.Of(File.ReadAllBytes(d1)),
                                                          d2 = Hash.Of(File.ReadAllBytes(d2)) } }
        }));
    }

    // ---------- what an install left ----------
    // every file and folder there, and what the small ones hold
    static string Look(string folder) =>
        !Directory.Exists(folder)
            ? "none"
            : string.Join("\n", Directory.EnumerateFileSystemEntries(folder, "*", SearchOption.AllDirectories)
                                    .OrderBy(x => x, StringComparer.Ordinal)
                                    .Select(x => x + (Directory.Exists(x) ? ""
                                                      : new FileInfo(x).Length > 1 << 20
                                                          ? " large"
                                                          : " " + Hash.Of(File.ReadAllBytes(x)))));
    static Exception Try(string dest, bool upgrade = false, CancellationToken ct = default)
    {
        try
        {
            Core.Install(dest, d1, d2, new Progress(), ct, upgrade);
            return null;
        }
        catch (Exception e)
        {
            return e;
        }
    }
    static void Refused(int code, string what, string dest, Exception e, string before)
    {
        string said = e == null ? "installed" : Core.Friendly(e);
        Is(e != null && Err.CodeOf(e) == code && said.StartsWith("E" + code + " · "),
           what + ": E" + code + ", and it said " + said);
        Is(said.Length > 40, what + ": in words too");
        string after = Look(Path.GetDirectoryName(dest));
        Is(after == before, what + ": nothing left and nothing touched\n" + before + "\n---\n" + after);
    }

    // ---------- the troubles ----------
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool DeviceIoControl(SafeFileHandle h, uint code, IntPtr i, int ni, IntPtr o, int no, out int back,
                                       IntPtr later);
    const uint FSCTL_SET_SPARSE = 0x900C4;

    static Exception FullHalfway(string dest, bool upgrade)
    {
        byte[] was = File.ReadAllBytes(d2);
        long free = new DriveInfo(Path.GetPathRoot(dest)).AvailableFreeSpace;
        bool grown = false;
        var stop = new CancellationTokenSource();
        var grows = Task.Factory.StartNew(
            () =>
            {
                string parent = Path.GetDirectoryName(dest), name = Path.GetFileName(dest) + ".stage-*";
                while (!stop.IsCancellationRequested)
                {
                    if (!Directory.EnumerateDirectories(parent, name)
                             .Any(x => File.Exists(Path.Combine(x, "Discs", "Disc 1.iso"))))
                        continue;
                    using var f = new FileStream(d2, FileMode.Open, FileAccess.Write, FileShare.ReadWrite);
                    if (!DeviceIoControl(f.SafeFileHandle, FSCTL_SET_SPARSE, IntPtr.Zero, 0, IntPtr.Zero, 0, out _,
                                         IntPtr.Zero))
                        throw new System.ComponentModel.Win32Exception();
                    f.SetLength(free + (64L << 30));
                    grown = true;
                    return;
                }
            },
            TaskCreationOptions.LongRunning);
        var e = Try(dest, upgrade);
        stop.Cancel();
        grows.Wait();
        File.Delete(d2);
        File.WriteAllBytes(d2, was);
        Is(grown, "the second disc grew while the first was copied");
        return e;
    }

    static Exception NoPermission(string dest, bool upgrade)
    {
        var folder = new DirectoryInfo(Path.GetDirectoryName(dest));
        var rule = new FileSystemAccessRule(WindowsIdentity.GetCurrent().User,
                                            FileSystemRights.CreateDirectories | FileSystemRights.CreateFiles,
                                            AccessControlType.Deny);
        var rules = folder.GetAccessControl();
        rules.AddAccessRule(rule);
        folder.SetAccessControl(rules);
        try
        {
            return Try(dest, upgrade);
        }
        finally
        {
            rules.RemoveAccessRule(rule);
            folder.SetAccessControl(rules);
        }
    }

    // (share: a game that runs still lets its file be read)
    static Exception InUse(string file, string dest, bool upgrade, FileShare share = FileShare.None)
    { using (new FileStream(file, FileMode.Open, FileAccess.Read, share)) return Try(dest, upgrade); }

    static void Troubles(string dest, bool upgrade)
    {
        string how = upgrade ? "over an older version" : "a new folder", before = Look(Path.GetDirectoryName(dest));
        Package(1L << 50);
        Refused(203, how + ", no room for it", dest, Try(dest, upgrade), before);
        Package();
        Refused(907, how + ", the disk full halfway", dest, FullHalfway(dest, upgrade), before);
        Refused(901, how + ", no permission", dest, NoPermission(dest, upgrade), before);
        Refused(905, how + ", a file of the package in use", dest,
                InUse(Path.Combine(payload, "bin", "mgstt_GGSEA4.exe"), dest, upgrade), before);
        Refused(905, how + ", a disc in use", dest, InUse(d2, dest, upgrade), before);
        if (upgrade)
            Refused(207, how + ", the old game open", dest,
                    InUse(Path.Combine(dest, "MGSTT.exe"), dest, true, FileShare.Read), before);
        File.WriteAllText(Path.Combine(payload, "MGSTT.exe"), "the l4uncher");
        Refused(204, how + ", a file of the package damaged", dest, Try(dest, upgrade), before);
        Package();
    }

    static void Installed(string dest, Exception e, string what)
    {
        Is(e == null, what + ": " + e);
        Is(Core.VerifyLayout(dest).region == "USA", what + ": whole");
        foreach (var f in program)
            Is(File.ReadAllBytes(Path.Combine(dest, Core.StorePath(f.Key))).SequenceEqual(f.Value),
               what + ": " + f.Key);
        for (int n = 1; n <= 2; n++)
            using (var a = File.OpenRead(n == 1 ? d1 : d2)) using (
                var b = File.OpenRead(Path.Combine(dest, "Discs", "Disc " + n + ".iso")))
            {
                var x = new byte[a.Length];
                var y = new byte[a.Length];
                a.Read(x, 0, x.Length);
                b.Read(y, 0, y.Length);
                Is(x.SequenceEqual(y), what + ": disc " + n);
            }
        Is(!Directory.EnumerateDirectories(Path.GetDirectoryName(dest), "*.stage-*").Any(),
           what + ": no folder of its work left");
    }

    static int Main(string[] args)
    {
        work = Path.GetFullPath(args[0]);
        string place = Of("Jogos do Zé"), dest = Path.Combine(place, "MGSTT");
        Directory.CreateDirectory(place);
        d1 = Of("one.iso");
        d2 = Of("two.iso");
        try
        {
            MakeDisc(d1, 0, 24 << 20);
            MakeDisc(d2, 1, 1 << 20);
            File.WriteAllText(Path.Combine(place, "of the player.txt"), "his own");
            Troubles(dest, false);
            Package();
            Installed(dest, Try(dest), "with the troubles over");
            // over that one, as an older version with a save in it
            Directory.CreateDirectory(Path.Combine(dest, "Profile", "saves"));
            File.WriteAllText(Path.Combine(dest, "Profile", "saves", "GGSEA4_A.raw"), "a save");
            Troubles(dest, true);
            Installed(dest, Try(dest, true), "then the new version over it");
            Is(File.ReadAllText(Path.Combine(dest, "Profile", "saves", "GGSEA4_A.raw")) == "a save", "with the save");
            Is(Directory.EnumerateDirectories(place, "MGSTT (*").Count() == 1, "and the old one kept beside it");
            Console.WriteLine(checks +
                              " checks: no room, a full disk halfway, no permission, files in use and damaged");
            return 0;
        }
        catch (Exception e)
        {
            Console.WriteLine(e.Message.StartsWith("failed: ") ? e.Message : e.ToString());
            return 1;
        }
        finally
        {
            if (Directory.Exists(payload)) Directory.Delete(payload, true);
            if (Directory.Exists(work)) Directory.Delete(work, true);
        }
    }
}
