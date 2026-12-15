// MGSTT 2.1 - the launcher's background snakes as a smooth reel.
// The frames (JPEG resources "<prefix>NNN") stay compressed in memory; a background thread decodes the current one,
// scales it to the window's size (the dark veil is baked into the frames), and swaps it in. The window's thread only copies it.
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;
using System.Reflection;
using System.Threading;

sealed class SnakeReel : IDisposable
{
    readonly byte[][] frames;
    readonly int fps;
    readonly Color tint;
    readonly object gate = new object();
    readonly Thread worker;
    readonly AutoResetEvent wake = new AutoResetEvent(false);
    Bitmap front, back;
    Size want = new Size(1, 1);
    volatile bool stop;
    int version;

    public volatile bool Paused, Slow, Still;
    public int Version
    {
        get {
            return Volatile.Read(ref version);
        }
    }
    public Size Size
    {
        get {
            lock (gate) return want;
        }
    }

    SnakeReel(byte[][] frames, int fps, Color tint)
    {
        this.frames = frames;
        this.fps = fps;
        this.tint = tint;
        worker = new Thread(Run) { IsBackground = true, Name = "SnakeReel", Priority = ThreadPriority.BelowNormal };
    }

    public static SnakeReel FromResources(string prefix, int fps, Color tint)
    {
        var names = Array.FindAll(LauncherArt.Names(), x => x.StartsWith(prefix, StringComparison.Ordinal));
        if (names.Length < 2) return null;
        Array.Sort(names, StringComparer.Ordinal);
        var data = new byte[names.Length][];
        for (int i = 0; i < names.Length; i++)
            using (var s = LauncherArt.Open(names[i])) using (var m = new MemoryStream())
            {
                s.CopyTo(m);
                data[i] = m.ToArray();
            }
        return new SnakeReel(data, fps, tint);
    }

    public void Start() { worker.Start(); }

    public void Resize(Size s)
    {
        if (s.Width < 1 || s.Height < 1) return;
        lock (gate)
        {
            if (want == s) return;
            want = s;
        }
        wake.Set();
    }

    // the window's thread: copy the ready frame (opaque, same size, no scaling)
    public void Draw(Graphics g, Point at)
    {
        lock (gate)
        {
            if (front != null) g.DrawImageUnscaled(front, at.X, at.Y);
        }
    }

    void Run()
    {
        var clock = System.Diagnostics.Stopwatch.StartNew();
        int shown = -1;
        Size shownSize = Size.Empty;
        {
            while (!stop)
            {
                if (Paused)
                {
                    wake.WaitOne(200);
                    continue;
                }
                Size size;
                lock (gate) size = want;
                long ms = clock.ElapsedMilliseconds;
                int index = Still ? 0 : (int)(ms * fps / 1000 % frames.Length);
                if (index != shown || size != shownSize)
                {
                    try
                    {
                        if (back == null || back.Size != size)
                        {
                            if (back != null) back.Dispose();
                            back = new Bitmap(size.Width, size.Height, PixelFormat.Format32bppPArgb);
                        }
                        // WIC (the Windows decoder) decodes and scales (Fant) in ~3.5 ms; GDI+'s DrawImage took ~70 ms
                        var dec = new System.Windows.Media.Imaging.JpegBitmapDecoder(
                            new MemoryStream(frames[index], false),
                            System.Windows.Media.Imaging.BitmapCreateOptions.None,
                            System.Windows.Media.Imaging.BitmapCacheOption.OnLoad);
                        var src = dec.Frames[0];
                        var scaled = new System.Windows.Media.Imaging.TransformedBitmap(
                            src, new System.Windows.Media.ScaleTransform(size.Width / (double)src.PixelWidth,
                                                                         size.Height / (double)src.PixelHeight));
                        var pargb = new System.Windows.Media.Imaging.FormatConvertedBitmap(
                            scaled, System.Windows.Media.PixelFormats.Pbgra32, null, 0);
                        var bd = back.LockBits(new Rectangle(0, 0, size.Width, size.Height), ImageLockMode.WriteOnly,
                                               PixelFormat.Format32bppPArgb);
                        try
                        {
                            int w = Math.Min(size.Width, pargb.PixelWidth),
                                h = Math.Min(size.Height, pargb.PixelHeight);
                            pargb.CopyPixels(new System.Windows.Int32Rect(0, 0, w, h), bd.Scan0,
                                             bd.Stride * size.Height, bd.Stride);
                        }
                        finally
                        {
                            back.UnlockBits(bd);
                        }
                        lock (gate)
                        {
                            var t = front;
                            front = back;
                            back = t;
                        }
                        shown = index;
                        shownSize = size;
                        Interlocked.Increment(ref version);
                    }
                    catch (Exception ignored)
                    {
                        Err.Ignore(ignored);
                    }
                }
                // next frame: 1/24 s (1/12 s while the window is in the background; held still: only a resize wakes it)
                int step = Slow ? 2000 / fps : 1000 / fps;
                int wait = Still ? 250 : (int)(step - clock.ElapsedMilliseconds % step);
                wake.WaitOne(Math.Max(1, wait));
            }
        }
    }

    public void Dispose()
    {
        stop = true;
        wake.Set();
        try
        {
            worker.Join(500);
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
        lock (gate)
        {
            if (front != null) front.Dispose();
            if (back != null) back.Dispose();
            front = back = null;
        }
    }
}
