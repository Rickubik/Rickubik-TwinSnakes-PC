// MGSTT 2.1 - the launcher's and installer's own sounds, made in code (no sound files, nothing from anyone else).
// Each sound is synthesized once (16-bit mono PCM, 44.1 kHz, built as a WAV in unmanaged memory that is never freed
// nor moved) and played by Windows' own winmm PlaySound (async). Any failure is silent: a sound never stops the window.
// MGSTT_UI_SOUND=0: no synthesized sound; the player's sound toggle mutes them too (Muted).
using System;
using System.Runtime.InteropServices;
using System.Diagnostics;

static class UiSound
{
    public enum Kind
    {
        Hover,
        Choose,
        Back,
        Launch,
        Snap,
        Alert
    }
    public static bool Muted;
    static readonly bool off = Environment.GetEnvironmentVariable("MGSTT_UI_SOUND") == "0";
    static readonly IntPtr[] cache = new IntPtr[6];
    static readonly Stopwatch clock = Stopwatch.StartNew();
    static long lastMain = -100000;

    [DllImport("winmm.dll", SetLastError = false)]
    static extern bool PlaySound(IntPtr data, IntPtr module, uint flags);
    const uint SND_ASYNC = 0x1, SND_NODEFAULT = 0x2, SND_MEMORY = 0x4, SND_NOSTOP = 0x10;

    public static void Play(Kind k)
    {
        if (off || Muted) return;
        try
        {
            // a hover tick never cuts a sound that is still playing
            if (k == Kind.Hover && clock.ElapsedMilliseconds - lastMain < 450) return;
            if (k != Kind.Hover) lastMain = clock.ElapsedMilliseconds;
            int i = (int)k;
            if (cache[i] == IntPtr.Zero) cache[i] = Wav(Make(k));
            PlaySound(cache[i], IntPtr.Zero, SND_ASYNC | SND_NODEFAULT | SND_MEMORY);
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
    }

    // the snap's crackle is ~1.1 s; the close waits for nothing (the dust effect lasts as long)
    public static void Stop()
    {
        try
        {
            PlaySound(IntPtr.Zero, IntPtr.Zero, 0);
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
    }

    const int Rate = 44100;

    static float[] Make(Kind k)
    {
        switch (k)
        {
        case Kind.Hover:
            return Tone(new[] { 2350.0 }, 0.022, 0.10, 220, 0);
        case Kind.Choose:
            return Join(Tone(new[] { 880.0 }, 0.055, 0.22, 60, 0.25), Tone(new[] { 1320.0 }, 0.05, 0.20, 55, 0.25),
                        Tone(new[] { 1760.0, 2640 }, 0.16, 0.17, 18, 0.15));
        case Kind.Back:
            return Join(Tone(new[] { 1175.0 }, 0.05, 0.18, 60, 0.2), Tone(new[] { 784.0 }, 0.11, 0.16, 26, 0.2));
        case Kind.Alert:
            return Join(Tone(new[] { 1046.5, 2093 }, 0.09, 0.18, 30, 0.1), Silence(0.04),
                        Tone(new[] { 1046.5, 2093 }, 0.18, 0.16, 16, 0.1));
        case Kind.Launch:
            return Launch();
        default:
            return Snap();
        }
    }

    // a decaying tone: partials (first = loudest), seconds, level, decay rate (1/s), a touch of square for bite
    static float[] Tone(double[] f, double sec, double level, double decay, double bite)
    {
        int n = (int)(sec * Rate);
        var o = new float[n];
        for (int i = 0; i < n; i++)
        {
            double t = (double)i / Rate,
                   env = Math.Exp(-decay * t) * Math.Min(1, t * 900) * Math.Min(1, (sec - t) * 300), v = 0;
            for (int p = 0; p < f.Length; p++)
            {
                double s = Math.Sin(2 * Math.PI * f[p] * t);
                v += (p == 0 ? 1 : 0.35) * ((1 - bite) * s + bite * Math.Sign(s) * 0.6);
            }
            o[i] = (float)(level * env * v);
        }
        return o;
    }

    static float[] Silence(double sec) => new float[(int)(sec * Rate)];

    static float[] Join(params float[][] parts)
    {
        int n = 0;
        foreach (var p in parts) n += p.Length;
        var o = new float[n];
        int at = 0;
        foreach (var p in parts)
        {
            Array.Copy(p, 0, o, at, p.Length);
            at += p.Length;
        }
        return o;
    }

    // PLAY: a rising sweep into a bright chord, like a radio link opening
    static float[] Launch()
    {
        double sec = 0.95;
        int n = (int)(sec * Rate);
        var o = new float[n];
        double ph = 0;
        double[] chord = { 523.25, 659.25, 783.99, 1046.5 };
        for (int i = 0; i < n; i++)
        {
            double t = (double)i / Rate, v = 0;
            if (t < 0.32)
            {
                double f = 260 + (900 - 260) * Math.Pow(t / 0.32, 1.6);
                ph += 2 * Math.PI * f / Rate;
                v += 0.16 * Math.Sin(ph) * Math.Min(1, t * 40) * (1 - t / 0.32 * 0.4);
            }
            if (t >= 0.28)
            {
                double u = t - 0.28, env = Math.Min(1, u * 120) * Math.Exp(-3.6 * u);
                for (int c = 0; c < chord.Length; c++) v += 0.075 * env * Math.Sin(2 * Math.PI * chord[c] * u + c);
            }
            o[i] = (float)(v * Math.Min(1, (sec - t) * 40));
        }
        return o;
    }

    // the close: the window turning to dust: a dense crackle that thins out over a soft falling hiss
    static float[] Snap()
    {
        double sec = 1.15;
        int n = (int)(sec * Rate);
        var o = new float[n];
        var rnd = new Random(1365);
        double lp = 0, hp = 0, prev = 0;
        for (int i = 0; i < n; i++)
        {
            double t = (double)i / Rate, noise = rnd.NextDouble() * 2 - 1;
            lp += (noise - lp) * (0.18 - 0.13 * t / sec);  // the hiss darkens as it falls
            o[i] = (float)(0.10 * lp * Math.Exp(-2.4 * t) * Math.Min(1, t * 60));
        }
        // grains: short bright clicks, many at first, fewer later
        for (int g = 0; g < 520; g++)
        {
            double t = Math.Pow(rnd.NextDouble(), 1.9) * (sec - 0.03);
            int at = (int)(t * Rate), len = 40 + rnd.Next(160);
            double amp = (0.10 + 0.22 * rnd.NextDouble()) * Math.Exp(-2.0 * t), f = 2200 + 4200 * rnd.NextDouble();
            for (int j = 0; j < len && at + j < n; j++)
                o[at + j] += (float)(amp * Math.Exp(-j / (len * 0.25)) * Math.Sin(2 * Math.PI * f * j / Rate));
        }
        // one dry snap at the start
        for (int j = 0; j < 900 && j < n; j++)
            o[j] += (float)(0.42 * Math.Exp(-j / 120.0) * (rnd.NextDouble() * 2 - 1));
        for (int i = 0; i < n; i++)
        {
            hp = 0.995 * (hp + o[i] - prev);
            prev = o[i];
            o[i] = (float)hp;
        }
        return o;
    }

    static IntPtr Wav(float[] s)
    {
        int bytes = s.Length * 2, total = 44 + bytes;
        IntPtr p = Marshal.AllocHGlobal(total);  // (kept for the life of the process: PlaySound reads it while playing)
        var b = new byte[total];
        void W32(int at, int v)
        {
            b[at] = (byte)v;
            b[at + 1] = (byte)(v >> 8);
            b[at + 2] = (byte)(v >> 16);
            b[at + 3] = (byte)(v >> 24);
        }
        void W16(int at, int v)
        {
            b[at] = (byte)v;
            b[at + 1] = (byte)(v >> 8);
        }
        void Tag(int at, string t)
        {
            for (int i = 0; i < 4; i++) b[at + i] = (byte)t[i];
        }
        Tag(0, "RIFF");
        W32(4, total - 8);
        Tag(8, "WAVE");
        Tag(12, "fmt ");
        W32(16, 16);
        W16(20, 1);
        W16(22, 1);
        W32(24, Rate);
        W32(28, Rate * 2);
        W16(32, 2);
        W16(34, 16);
        Tag(36, "data");
        W32(40, bytes);
        for (int i = 0; i < s.Length; i++)
        {
            int v = (int)Math.Round(Math.Max(-1, Math.Min(1, s[i])) * 30000);
            W16(44 + i * 2, v);
        }
        Marshal.Copy(b, 0, p, total);
        return p;
    }
}
