// MGSTT 2.1 - the installer's data: the bundle's manifest, the disc table, the installed edition, progress.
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

// ---------------------------------------------------------------------------------------------------------------------
// the bundle's data
// ---------------------------------------------------------------------------------------------------------------------
class FileEntry
{
    public string path { get; set; }
    public string sha256 { get; set; }
    public string region { get; set; }
    public long bytes { get; set; }
}
class DiscEntry
{
    public string region { get; set; }
    public string id { get; set; }
    public string exe { get; set; }
    public string d1 { get; set; }
    public string d2 { get; set; }
}
class Bundle
{
    public string version { get; set; }
    public string status { get; set; }
    public List<FileEntry> files { get; set; }
    public List<DiscEntry> discs { get; set; }
}
class Installed
{
    public string version { get; set; }
    public string region { get; set; }
    public string exe { get; set; }
    public string disc1 { get; set; }
    public string disc2 { get; set; }
    public string profile { get; set; }
}

sealed class Progress
{
    public long Done, Total;
    public string Phase = "";
    public List<string> Without = new List<string>();  // the packs left out: only in the player's own "pacotes" folder
    public string Kept;                                // where the older version is, after an update over it
    public double Fraction => Total <= 0 ? 0 : Math.Min(1.0, (double)Interlocked.Read(ref Done) / Total);
    // The stage that runs: which of how many, what was done as it began, and how much it has to do. How long each took
    // goes to the record (Times: Profile\logs\install-times.txt, and what --install-local prints).
    public int Stage, Stages;
    public long StageFrom, StageBytes;
    readonly Stopwatch clock = new Stopwatch();
    readonly List<string> times = new List<string>();
    string stage;
    public double StageFraction =>
        StageBytes <= 0 ? 0 : Math.Max(0, Math.Min(1.0, (double)(Interlocked.Read(ref Done) - StageFrom) / StageBytes));
    public void Begin(string name, long bytes)
    {
        End();
        stage = name;
        StageFrom = Interlocked.Read(ref Done);
        StageBytes = bytes;
        Stage++;
        clock.Restart();
    }
    public void End()
    {
        if (stage != null) Note(stage, Interlocked.Read(ref Done) - StageFrom, clock.Elapsed.TotalSeconds);
        stage = null;
    }
    public void Note(string what, long bytes, double seconds)
    {
        string line = string.Format(System.Globalization.CultureInfo.InvariantCulture,
                                    "{0,8:0.0} s {1,8:0} MB {2,6:0} MB/s  {3}", seconds, bytes / 1048576.0,
                                    seconds > 0 ? bytes / 1048576.0 / seconds : 0, what);
        lock (times) times.Add(line);
    }
    public string[] Times
    {
        get
        {
            lock (times) return times.ToArray();
        }
    }
}
