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
    public double Fraction => Total <= 0 ? 0 : Math.Min(1.0, (double)Interlocked.Read(ref Done) / Total);
}
