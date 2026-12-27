// MGSTT 2.1 - one cutscene's sound inside demo.dat: an Ogg Vorbis stream in pieces, between the scene's other records.
// Used by SpanishVoices.cs and FanDub.cs; every piece keeps its place and size.
using System.Collections.Generic;
using System.IO;
using System.Linq;

static class DemoScene
{
    const int Sector = 2048;
    public sealed class Piece
    {
        public long At;
        public int Room;
        public uint Time;  // when the game hands it over (1/300 s)
    }
    static uint Be(byte[] b, int o) => (uint)(b[o] << 24 | b[o + 1] << 16 | b[o + 2] << 8 | b[o + 3]);
    public static List<Piece> Pieces(Stream f, int sector)
    {
        var o = new List<Piece>();
        long p = (long)sector * Sector;
        var h = new byte[16];
        bool index = true, first = true;
        for (int n = 0; n < 200000; n++)
        {
            f.Position = p;
            if (f.Read(h, 0, 16) != 16) break;
            if (index && Be(h, 0) == 0x10)
            {
                p += 16;
                continue;
            }
            if (n == 0) break;  // (a scene starts with its index)
            index = false;
            uint size = Be(h, 4);
            if (h[2] == 0 && h[3] == 0xF0 && o.Count > 0) return o;
            if (size < 16 || size > 1 << 24) break;
            if (Be(h, 0) == 1)
            {
                if (!first && size > 16) o.Add(new Piece { At = p + 16, Room = (int)size - 16, Time = Be(h, 8) });
                first = false;
            }
            p += size;
        }
        throw new InvalidDataException("demo.dat: no scene at sector " + sector.ToString("X"));
    }
    public static byte[] Read(Stream f, List<Piece> scene)
    {
        var o = new byte[scene.Sum(x => x.Room)];
        int n = 0;
        foreach (var x in scene)
        {
            f.Position = x.At;
            for (int k = 0; k < x.Room;)
            {
                int r = f.Read(o, n + k, x.Room - k);
                if (r <= 0) throw new InvalidDataException("demo.dat: cut short");
                k += r;
            }
            n += x.Room;
        }
        return o;
    }
    public static void Write(Stream f, List<Piece> scene, byte[] sound)
    {
        int n = 0;
        foreach (var x in scene)
        {
            f.Position = x.At;
            f.Write(sound, n, x.Room);
            n += x.Room;
        }
    }
    // the game hands each piece over by the clock: none may come later than it is played (2 seconds to spare)
    public static void CheckTimes(byte[] ogg, List<Piece> scene, int rate)
    {
        var reach = VorbisScene.PieceTimes(ogg, rate);
        for (int j = 7, at = scene.Take(7).Sum(x => x.Room); j < scene.Count; at += scene[j++].Room)
            if (at < ogg.Length && reach(at) - scene[j].Time < 600) throw new InvalidDataException("Vorbis: timing");
    }
}
