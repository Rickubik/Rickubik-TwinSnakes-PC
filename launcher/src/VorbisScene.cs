// MGSTT 2.1 - a cutscene's sound (one Ogg Vorbis stream), changed in place: the packets a change touches are encoded
// again with the stream's own codebooks and block sizes, the others stay byte for byte. Used by SpanishVoices.cs.
// Only what the game's own streams use: floor type 1, residue types 1 and 2, one stream per file.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;

sealed class VorbisScene
{
    // ---------- bits (least significant first) ----------
    sealed class BitReader
    {
        readonly byte[] d;
        int at;
        public bool End;
        public BitReader(byte[] data) { d = data; }
        public int Bit()
        {
            if (at >> 3 >= d.Length)
            {
                End = true;
                return 0;
            }
            int v = d[at >> 3] >> (at & 7) & 1;
            at++;
            return v;
        }
        public uint Read(int n)
        {
            uint v = 0;
            for (int i = 0; i < n; i++) v |= (uint)Bit() << i;
            return v;
        }
    }
    sealed class BitWriter
    {
        readonly List<byte> d = new List<byte>();
        int used = 8;
        public void Bit(int v)
        {
            if (used == 8)
            {
                d.Add(0);
                used = 0;
            }
            if (v != 0) d[d.Count - 1] |= (byte)(1 << used);
            used++;
        }
        public void Write(uint v, int n)
        {
            for (int i = 0; i < n; i++) Bit((int)(v >> i & 1));
        }
        public byte[] ToArray() => d.ToArray();
    }
    static int Ilog(uint v)
    {
        int n = 0;
        for (; v != 0; v >>= 1) n++;
        return n;
    }
    static InvalidDataException Bad(string why) => new InvalidDataException("Vorbis: " + why);

    // ---------- the setup header ----------
    sealed class Book
    {
        public int Dim, Entries;
        public int[] Len;
        public uint[] Code;     // the first bit read is the highest one
        public float[] Vec;     // Entries * Dim (null: no values)
        float[] grid;           // one dimension's values when every dimension takes the same ones
        readonly List<int[]> tree = new List<int[]>();
        int[] used;

        public Book(BitReader r)
        {
            if (r.Read(24) != 0x564342) throw Bad("codebook");
            Dim = (int)r.Read(16);
            Entries = (int)r.Read(24);
            Len = new int[Entries];
            if (r.Bit() != 0)  // ordered
            {
                int len = (int)r.Read(5) + 1;
                for (int i = 0; i < Entries; len++)
                {
                    int n = (int)r.Read(Ilog((uint)(Entries - i)));
                    if (i + n > Entries || len > 32) throw Bad("codebook lengths");
                    for (int k = 0; k < n; k++) Len[i++] = len;
                }
            }
            else
            {
                bool sparse = r.Bit() != 0;
                for (int i = 0; i < Entries; i++) Len[i] = !sparse || r.Bit() != 0 ? (int)r.Read(5) + 1 : 0;
            }
            Assign();
            int lookup = (int)r.Read(4);
            if (lookup == 0) return;
            if (lookup > 2) throw Bad("codebook lookup");
            double min = Float32(r.Read(32)), delta = Float32(r.Read(32));
            int bits = (int)r.Read(4) + 1;
            bool seq = r.Bit() != 0;
            int values = Entries * Dim;
            if (lookup == 1)
            {
                values = 1;
                while (Pow(values + 1, Dim) <= Entries) values++;
            }
            var mult = new uint[values];
            for (int i = 0; i < values; i++) mult[i] = r.Read(bits);
            Vec = new float[Entries * Dim];
            for (int e = 0; e < Entries; e++)
            {
                double last = 0;
                long div = 1;
                for (int k = 0; k < Dim; k++)
                {
                    uint m = lookup == 1 ? mult[e / div % values] : mult[e * Dim + k];
                    double v = m * delta + min + last;
                    if (seq) last = v;
                    Vec[e * Dim + k] = (float)v;
                    div *= values;
                }
            }
            if (lookup == 1 && !seq)
            {
                grid = new float[values];
                for (int i = 0; i < values; i++) grid[i] = (float)(mult[i] * delta + min);
            }
        }
        static long Pow(long b, int e)
        {
            long v = 1;
            for (int i = 0; i < e && v < int.MaxValue; i++) v *= b;
            return v;
        }
        static double Float32(uint x)
        {
            double m = x & 0x1FFFFF;
            if ((x & 0x80000000u) != 0) m = -m;
            return m * Math.Pow(2, (int)(x >> 21 & 0x3FF) - 788);
        }
        // each entry in order takes the lowest free codeword of its length
        void Assign()
        {
            Code = new uint[Entries];
            used = Enumerable.Range(0, Entries).Where(i => Len[i] > 0).ToArray();
            tree.Add(new[] { -1, -1 });
            var next = new uint[33];
            foreach (int i in used)
            {
                int len = Len[i];
                uint entry = next[len];
                if (len < 32 && entry >> len != 0) throw Bad("codebook tree");
                Code[i] = entry;
                for (int j = len; j > 0; j--)
                {
                    if ((next[j] & 1) != 0)
                    {
                        next[j] = j == 1 ? next[1] + 1 : next[j - 1] << 1;
                        break;
                    }
                    next[j]++;
                }
                for (int j = len + 1; j < 33; j++)
                {
                    if (next[j] >> 1 != entry) break;
                    entry = next[j];
                    next[j] = next[j - 1] << 1;
                }
                int n = 0;
                for (int b = len - 1; b >= 0; b--)
                {
                    int s = (int)(Code[i] >> b & 1);
                    if (b == 0)
                        tree[n][s] = ~i - 1;
                    else
                    {
                        if (tree[n][s] == -1)
                        {
                            tree[n][s] = tree.Count;
                            tree.Add(new[] { -1, -1 });
                        }
                        n = tree[n][s];
                    }
                }
            }
        }
        public int Decode(BitReader r)
        {
            int n = 0;
            while (true)
            {
                n = tree[n][r.Bit()];
                if (r.End || n == -1) return -1;
                if (n < -1) return ~(n + 1);
            }
        }
        public void Encode(BitWriter w, int e)
        {
            for (int b = Len[e] - 1; b >= 0; b--) w.Bit((int)(Code[e] >> b & 1));
        }
        // the entry nearest to x[at..]
        public int Nearest(float[] x, int at)
        {
            if (grid != null)
            {
                int e = 0, div = 1;
                for (int k = 0; k < Dim; k++, div *= grid.Length)
                {
                    int best = 0;
                    float d = float.MaxValue;
                    for (int i = 0; i < grid.Length; i++)
                    {
                        float t = Math.Abs(x[at + k] - grid[i]);
                        if (t < d)
                        {
                            d = t;
                            best = i;
                        }
                    }
                    e += best * div;
                }
                if (Len[e] > 0) return e;
            }
            int found = used[0];
            float dist = float.MaxValue;
            foreach (int e in used)
            {
                float s = 0;
                for (int k = 0; k < Dim && s < dist; k++)
                {
                    float t = x[at + k] - Vec[e * Dim + k];
                    s += t * t;
                }
                if (s < dist)
                {
                    dist = s;
                    found = e;
                }
            }
            return found;
        }
    }
    sealed class Floor
    {
        public int[] PartClass, Dim, Sub, Master, X, Order, Low, High;
        public int[][] Books;
        public int Mult;
        public static readonly int[] Ranges = { 256, 128, 86, 64 };
        public int Range => Ranges[Mult - 1];

        public Floor(BitReader r)
        {
            if (r.Read(16) != 1) throw Bad("floor type");
            int parts = (int)r.Read(5);
            PartClass = new int[parts];
            for (int i = 0; i < parts; i++) PartClass[i] = (int)r.Read(4);
            int classes = parts == 0 ? 0 : PartClass.Max() + 1;
            Dim = new int[classes];
            Sub = new int[classes];
            Master = new int[classes];
            Books = new int [classes][];
            for (int c = 0; c < classes; c++)
            {
                Dim[c] = (int)r.Read(3) + 1;
                Sub[c] = (int)r.Read(2);
                Master[c] = Sub[c] > 0 ? (int)r.Read(8) : -1;
                Books[c] = new int[1 << Sub[c]];
                for (int j = 0; j < Books[c].Length; j++) Books[c][j] = (int)r.Read(8) - 1;
            }
            Mult = (int)r.Read(2) + 1;
            int bits = (int)r.Read(4);
            var x = new List<int> { 0, 1 << bits };
            foreach (int c in PartClass)
                for (int j = 0; j < Dim[c]; j++) x.Add((int)r.Read(bits));
            X = x.ToArray();
            Order = Enumerable.Range(0, X.Length).OrderBy(i => X[i]).ToArray();
            Low = new int[X.Length];
            High = new int[X.Length];
            for (int i = 2; i < X.Length; i++)
            {
                int lo = 0, hi = 1;
                for (int j = 0; j < i; j++)
                {
                    if (X[j] < X[i] && X[j] > X[lo]) lo = j;
                    if (X[j] > X[i] && X[j] < X[hi]) hi = j;
                }
                Low[i] = lo;
                High[i] = hi;
            }
        }
        public int Predict(int[] y, int i)
        {
            int l = Low[i], h = High[i], dy = y[h] - y[l], adx = X[h] - X[l];
            int off = Math.Abs(dy) * (X[i] - X[l]) / adx;
            return dy < 0 ? y[l] - off : y[l] + off;
        }
        // the curve through the posts in use
        public float[] Curve(int[] y, bool[] on, int n)
        {
            var o = new float[n];
            int lx = 0, ly = y[0] * Mult, hx = 0, hy = ly;
            for (int q = 1; q < Order.Length; q++)
            {
                int i = Order[q];
                if (!on[i]) continue;
                hx = X[i];
                hy = y[i] * Mult;
                Line(lx, ly, hx, hy, o);
                lx = hx;
                ly = hy;
            }
            for (int x = hx; x < n; x++) o[x] = Db[hy];
            return o;
        }
        static void Line(int x0, int y0, int x1, int y1, float[] o)
        {
            int dy = y1 - y0, adx = x1 - x0, b = dy / adx, sy = dy < 0 ? b - 1 : b + 1;
            int ady = Math.Abs(dy) - Math.Abs(b) * adx, err = 0, y = y0;
            for (int x = x0; x < x1 && x < o.Length; x++)
            {
                if (x > x0)
                {
                    err += ady;
                    if (err >= adx)
                    {
                        err -= adx;
                        y += sy;
                    }
                    else
                        y += b;
                }
                o[x] = Db[Math.Max(0, Math.Min(255, y))];
            }
        }
    }
    // (the format's table of floor steps, a geometric one from 1.0649863e-07 to 1)
    static readonly float[] Db =
        Enumerable.Range(0, 256).Select(i => (float)Math.Exp((i - 255) * (-Math.Log(1.0649863e-07) / 255))).ToArray();
    sealed class Residue
    {
        public int Type, Begin, End, Size, Classes, ClassBook;
        public int[][] Books;
        public Residue(BitReader r)
        {
            Type = (int)r.Read(16);
            if (Type != 1 && Type != 2) throw Bad("residue type");
            Begin = (int)r.Read(24);
            End = (int)r.Read(24);
            Size = (int)r.Read(24) + 1;
            Classes = (int)r.Read(6) + 1;
            ClassBook = (int)r.Read(8);
            var cascade = new int[Classes];
            for (int i = 0; i < Classes; i++)
            {
                int low = (int)r.Read(3);
                cascade[i] = low | (r.Bit() != 0 ? (int)r.Read(5) << 3 : 0);
            }
            Books = new int [Classes][];
            for (int i = 0; i < Classes; i++)
            {
                Books[i] = new int[8];
                for (int j = 0; j < 8; j++) Books[i][j] = (cascade[i] >> j & 1) != 0 ? (int)r.Read(8) : -1;
            }
        }
    }
    sealed class Mapping
    {
        public int[] Mag = new int[0], Ang = new int[0], Mux, FloorOf, ResidueOf;
        public Mapping(BitReader r, int channels)
        {
            if (r.Read(16) != 0) throw Bad("mapping type");
            int sub = r.Bit() != 0 ? (int)r.Read(4) + 1 : 1;
            if (r.Bit() != 0)
            {
                int steps = (int)r.Read(8) + 1, bits = Ilog((uint)(channels - 1));
                Mag = new int[steps];
                Ang = new int[steps];
                for (int i = 0; i < steps; i++)
                {
                    Mag[i] = (int)r.Read(bits);
                    Ang[i] = (int)r.Read(bits);
                }
            }
            r.Read(2);
            Mux = new int[channels];
            if (sub > 1)
                for (int i = 0; i < channels; i++) Mux[i] = (int)r.Read(4);
            FloorOf = new int[sub];
            ResidueOf = new int[sub];
            for (int i = 0; i < sub; i++)
            {
                r.Read(8);
                FloorOf[i] = (int)r.Read(8);
                ResidueOf[i] = (int)r.Read(8);
            }
        }
    }

    // ---------- the stream ----------
    sealed class Page
    {
        public int At, Size, Header;
        public long Granule;
        public int Flags, FirstPacket, EndPacket;  // packets that start here / that end by here
    }
    public int Channels, Rate;
    public long Samples;  // the last page's position: the sound's length
    int[] block;
    Book[] books;
    Floor[] floors;
    Residue[] residues;
    Mapping[] mappings;
    bool[] modeLong;
    int[] modeMap;
    readonly byte[] ogg;
    readonly List<Page> pages = new List<Page>();
    readonly List<byte[]> packets = new List<byte[]>();  // (the sound's; the three headers left out)
    int[] size, mode;
    int[] prevLong, nextLong;
    long[] centre;

    public VorbisScene(byte[] stream)
    {
        ogg = stream;
        var all = new List<byte[]>();
        var cur = new MemoryStream();
        for (int p = 0; p + 27 <= ogg.Length;)
        {
            if (ogg[p] != 'O' || ogg[p + 1] != 'g' || ogg[p + 2] != 'g' || ogg[p + 3] != 'S') break;
            int ns = ogg[p + 26], q = p + 27 + ns;
            var pg = new Page { At = p, Header = 27 + ns, Granule = BitConverter.ToInt64(ogg, p + 6),
                                Flags = ogg[p + 5], FirstPacket = all.Count + (cur.Length > 0 ? 1 : 0) };
            for (int i = 0; i < ns; i++)
            {
                int n = ogg[p + 27 + i];
                cur.Write(ogg, q, n);
                q += n;
                if (n == 255) continue;
                all.Add(cur.ToArray());
                cur = new MemoryStream();
            }
            pg.Size = q - p;
            pg.EndPacket = all.Count;
            pages.Add(pg);
            p = q;
        }
        if (all.Count < 4) throw Bad("headers");
        ReadHeaders(all[0], all[2]);
        packets.AddRange(all.Skip(3));
        foreach (var pg in pages)
        {
            pg.FirstPacket -= 3;
            pg.EndPacket -= 3;
        }
        Samples = pages.Last().Granule;
        int c = packets.Count;
        size = new int[c];
        mode = new int[c];
        prevLong = new int[c];
        nextLong = new int[c];
        centre = new long[c];
        int heard = -1;
        for (int i = 0; i < c; i++)
        {
            var r = new BitReader(packets[i]);
            centre[i] = heard < 0 ? 0 : centre[heard];
            if (r.Bit() != 0 || packets[i].Length == 0) continue;  // (not sound: players skip it, size 0 here)
            mode[i] = (int)r.Read(Ilog((uint)(modeLong.Length - 1)));
            bool big = modeLong[mode[i]];
            size[i] = block[big ? 1 : 0];
            prevLong[i] = big ? r.Bit() : 0;
            nextLong[i] = big ? r.Bit() : 0;
            if (heard >= 0) centre[i] += size[heard] / 4 + size[i] / 4;
            heard = i;
        }
        foreach (var pg in pages.Take(pages.Count - 1))
            if (pg.EndPacket > 0 && pg.Granule >= 0 && centre[pg.EndPacket - 1] != pg.Granule) throw Bad("positions");
    }
    void ReadHeaders(byte[] id, byte[] setup)
    {
        if (id.Length < 30 || id[0] != 1 || setup[0] != 5) throw Bad("headers");
        Channels = id[11];
        Rate = BitConverter.ToInt32(id, 12);
        block = new[] { 1 << (id[28] & 15), 1 << (id[28] >> 4) };
        var r = new BitReader(setup);
        for (int i = 0; i < 7; i++) r.Read(8);
        books = new Book[r.Read(8) + 1];
        for (int i = 0; i < books.Length; i++) books[i] = new Book(r);
        int times = (int)r.Read(6) + 1;
        for (int i = 0; i < times; i++) r.Read(16);
        floors = new Floor[r.Read(6) + 1];
        for (int i = 0; i < floors.Length; i++) floors[i] = new Floor(r);
        residues = new Residue[r.Read(6) + 1];
        for (int i = 0; i < residues.Length; i++) residues[i] = new Residue(r);
        mappings = new Mapping[r.Read(6) + 1];
        for (int i = 0; i < mappings.Length; i++) mappings[i] = new Mapping(r, Channels);
        int modes = (int)r.Read(6) + 1;
        modeLong = new bool[modes];
        modeMap = new int[modes];
        for (int i = 0; i < modes; i++)
        {
            modeLong[i] = r.Bit() != 0;
            r.Read(32);
            modeMap[i] = (int)r.Read(8);
        }
        if (r.Bit() == 0 || r.End) throw Bad("setup");
    }

    // ---------- transform ----------
    // (4 / n times the sum forward, the plain sum back: with the window twice, the overlap gives the sound again)
    sealed class Mdct
    {
        readonly int n;
        readonly double[] cr, ci, tr, ti;
        public Mdct(int size)
        {
            n = size;
            int m = n / 2;
            cr = new double[m];
            ci = new double[m];
            tr = new double[m];
            ti = new double[m];
            for (int i = 0; i < m; i++)
            {
                cr[i] = Math.Cos(-2 * Math.PI * i / n);
                ci[i] = Math.Sin(-2 * Math.PI * i / n);
            }
        }
        // in place, length n, e^(-2 pi i j k / n)
        void Fft(double[] a, double[] b)
        {
            for (int i = 1, j = 0; i < n; i++)
            {
                int bit = n >> 1;
                for (; (j & bit) != 0; bit >>= 1) j ^= bit;
                j ^= bit;
                if (i < j)
                {
                    double t = a[i];
                    a[i] = a[j];
                    a[j] = t;
                    t = b[i];
                    b[i] = b[j];
                    b[j] = t;
                }
            }
            for (int len = 2; len <= n; len <<= 1)
            {
                int half = len / 2, step = n / len;
                for (int i = 0; i < n; i += len)
                    for (int k = 0; k < half; k++)
                    {
                        double wr = cr[k * step], wi = ci[k * step];
                        int p = i + k, q = p + half;
                        double xr = a[q] * wr - b[q] * wi, xi = a[q] * wi + b[q] * wr;
                        a[q] = a[p] - xr;
                        b[q] = b[p] - xi;
                        a[p] += xr;
                        b[p] += xi;
                    }
            }
        }
        // X[k] = 4/n sum x[i] cos(2 pi / n (i + 1/2 + n/4)(k + 1/2))
        public float[] Forward(double[] x)
        {
            var a = new double[n];
            var b = new double[n];
            for (int i = 0; i < n; i++)
            {
                double t = -Math.PI * i / n;
                a[i] = x[i] * Math.Cos(t);
                b[i] = x[i] * Math.Sin(t);
            }
            Fft(a, b);
            var o = new float[n / 2];
            double n0 = 0.5 + n / 4.0;
            for (int k = 0; k < n / 2; k++)
            {
                double t = -2 * Math.PI / n * n0 * (k + 0.5);
                o[k] = (float)(4.0 / n * (a[k] * Math.Cos(t) - b[k] * Math.Sin(t)));
            }
            return o;
        }
        public double[] Inverse(float[] X)
        {
            var a = new double[n];
            var b = new double[n];
            double n0 = 0.5 + n / 4.0;
            for (int k = 0; k < n / 2; k++)
            {
                double t = -2 * Math.PI / n * n0 * k;
                a[k] = X[k] * Math.Cos(t);
                b[k] = X[k] * Math.Sin(t);
            }
            Fft(a, b);
            var o = new double[n];
            for (int i = 0; i < n; i++)
            {
                double t = -Math.PI / n * (i + n0);
                o[i] = a[i] * Math.Cos(t) - b[i] * Math.Sin(t);
            }
            return o;
        }
    }
    readonly Dictionary<int, Mdct> transforms = new Dictionary<int, Mdct>();
    Mdct Transform(int n)
    {
        lock (transforms)
        {
            if (!transforms.TryGetValue(n, out var m)) transforms[n] = m = new Mdct(n);
            return m;
        }
    }
    double[] Window(int i)
    {
        int n = size[i];
        bool big = n == block[1] && block[1] != block[0];
        int left = big && prevLong[i] == 0 ? block[0] : n, right = big && nextLong[i] == 0 ? block[0] : n;
        var w = new double[n];
        for (int s = 0; s < n; s++)
        {
            int half = s < n / 2 ? left : right;
            int k = s < n / 2 ? s - (n / 4 - half / 4) : n - 1 - s - (n / 4 - half / 4);
            double v = k < 0 ? 0 : k >= half / 2 ? 1 : Math.Sin((k + 0.5) / half * Math.PI);
            w[s] = Math.Sin(Math.PI / 2 * v * v);
        }
        return w;
    }

    // ---------- packets ----------
    float[][] DecodePacket(int i)
    {
        int n2 = size[i] / 2;
        var r = new BitReader(packets[i]);
        r.Bit();
        r.Read(Ilog((uint)(modeLong.Length - 1)));
        if (modeLong[mode[i]]) r.Read(2);
        var map = mappings[modeMap[mode[i]]];
        var curve = new float [Channels][];
        for (int c = 0; c < Channels; c++)
        {
            var f = floors[map.FloorOf[map.Mux[c]]];
            if (r.Bit() == 0) continue;
            int bits = Ilog((uint)(f.Range - 1));
            var y = new int[f.X.Length];
            var on = new bool[f.X.Length];
            y[0] = (int)r.Read(bits);
            y[1] = (int)r.Read(bits);
            on[0] = on[1] = true;
            int at = 2;
            foreach (int k in f.PartClass)
            {
                int sub = f.Sub[k], cval = sub > 0 ? books[f.Master[k]].Decode(r) : 0;
                for (int j = 0; j < f.Dim[k]; j++, at++)
                {
                    int b = f.Books[k][cval & (1 << sub) - 1];
                    cval >>= sub;
                    y[at] = b >= 0 ? books[b].Decode(r) : 0;
                }
            }
            for (int p = 2; p < y.Length; p++)
            {
                int pred = f.Predict(y, p), v = y[p], up = f.Range - pred, room = Math.Min(up, pred);
                y[p] = pred;
                if (v == 0) continue;
                on[f.Low[p]] = on[f.High[p]] = on[p] = true;
                if (v >= room * 2)
                    y[p] = up > pred ? v : pred - v + up - 1;
                else
                    y[p] = (v & 1) != 0 ? pred - (v + 1) / 2 : pred + v / 2;
            }
            curve[c] = f.Curve(y, on, n2);
        }
        var used = curve.Select(x => x != null).ToArray();
        for (int s = 0; s < map.Mag.Length; s++)
            if (used[map.Mag[s]] || used[map.Ang[s]]) used[map.Mag[s]] = used[map.Ang[s]] = true;
        var spec = new float [Channels][];
        for (int c = 0; c < Channels; c++) spec[c] = new float[n2];
        for (int s = 0; s < map.ResidueOf.Length; s++)
        {
            var ch = Enumerable.Range(0, Channels).Where(c => map.Mux[c] == s).ToArray();
            DecodeResidue(r, residues[map.ResidueOf[s]], ch, used, spec, n2);
        }
        for (int s = map.Mag.Length - 1; s >= 0; s--)
        {
            float[] m = spec[map.Mag[s]], a = spec[map.Ang[s]];
            for (int k = 0; k < n2; k++)
            {
                float mv = m[k], av = a[k];
                if (mv > 0)
                {
                    m[k] = av > 0 ? mv : mv + av;
                    a[k] = av > 0 ? mv - av : mv;
                }
                else
                {
                    m[k] = av > 0 ? mv : mv - av;
                    a[k] = av > 0 ? mv + av : mv;
                }
            }
        }
        for (int c = 0; c < Channels; c++)
            for (int k = 0; k < n2; k++) spec[c][k] = curve[c] == null ? 0 : spec[c][k] * curve[c][k];
        return spec;
    }
    void DecodeResidue(BitReader r, Residue res, int[] ch, bool[] used, float[][] spec, int n2)
    {
        bool two = res.Type == 2;
        if (two && !ch.Any(c => used[c])) return;
        int vectors = two ? 1 : ch.Length, len = two ? n2 * ch.Length : n2;
        var v = new float [vectors][];
        for (int i = 0; i < vectors; i++) v[i] = new float[len];
        int parts = Math.Max(0, Math.Min(res.End, len) - Math.Min(res.Begin, len)) / res.Size;
        var cb = books[res.ClassBook];
        var cls = new int[vectors, parts + cb.Dim];
        for (int pass = 0; pass < 8; pass++)
            for (int p = 0; p < parts;)
            {
                if (pass == 0)
                    for (int j = 0; j < vectors; j++)
                    {
                        if (!two && !used[ch[j]]) continue;
                        int t = cb.Decode(r);
                        if (t < 0) goto end;
                        for (int i = cb.Dim - 1; i >= 0; i--, t /= res.Classes) cls[j, p + i] = t % res.Classes;
                    }
                for (int i = 0; i < cb.Dim && p < parts; i++, p++)
                    for (int j = 0; j < vectors; j++)
                    {
                        if (!two && !used[ch[j]]) continue;
                        int b = res.Books[cls[j, p]][pass];
                        if (b < 0) continue;
                        var bk = books[b];
                        for (int k = 0, at = res.Begin + p * res.Size; k < res.Size; k += bk.Dim)
                        {
                            int e = bk.Decode(r);
                            if (e < 0) goto end;
                            for (int d = 0; d < bk.Dim; d++) v[j][at + k + d] += bk.Vec[e * bk.Dim + d];
                        }
                    }
            }
    end:
        for (int j = 0; j < ch.Length; j++)
            for (int k = 0; k < n2; k++) spec[ch[j]][k] = two ? v[0][k * ch.Length + j] : v[j][k];
    }

    // the sound from sample `from` to `to` (-1..1 per channel; exact inside, packets before `from` read as needed)
    public float[][] Decode(long from, long to)
    {
        var o = new double [Channels][];
        for (int c = 0; c < Channels; c++) o[c] = new double[to - from];
        for (int i = 0; i < packets.Count; i++)
        {
            long s0 = centre[i] - size[i] / 2;
            if (size[i] == 0 || s0 + size[i] <= from || s0 >= to) continue;
            var spec = DecodePacket(i);
            var w = Window(i);
            for (int c = 0; c < Channels; c++)
            {
                var y = Transform(size[i]).Inverse(spec[c]);
                for (int s = 0; s < size[i]; s++)
                {
                    long t = s0 + s - from;
                    if (t >= 0 && t < o[c].Length) o[c][t] += y[s] * w[s];
                }
            }
        }
        return o.Select(x => x.Select(v => (float)v).ToArray()).ToArray();
    }

    // ---------- encoding ----------
    // the floor: the spectrum's own level around each post (a third of an octave or so), `offset` dB away
    int[] FloorPosts(Floor f, float[] spec, double offset)
    {
        int n = spec.Length;
        var sum = new double[n + 1];
        for (int k = 0; k < n; k++) sum[k + 1] = sum[k] + (double)spec[k] * spec[k];
        double all = sum[n];
        if (all < 1e-12) return null;
        double hz = Rate / 2.0 / n, step = -Math.Log(1.0649863e-07) / 255 * 20 / Math.Log(10);  // dB per table step
        var y = new int[f.X.Length];
        for (int i = 0; i < y.Length; i++)
        {
            int x = Math.Min(f.X[i], n - 1);
            double half = Math.Max(1.5, Math.Max(120 / hz, x * 0.12));
            int a = Math.Max(0, (int)(x - half)), b = Math.Min(n, (int)(x + half) + 1);
            double db = 10 * Math.Log10((sum[b] - sum[a]) / (b - a) + 1e-14);
            // (quieter bands get relatively less, as the ear asks: 0.75 of the level's own range)
            double level = db * 0.75 - 18 + offset;
            level = Math.Max(level, -112);
            y[i] = Math.Max(0, Math.Min(f.Range - 1, (int)Math.Round((level / step + 255) / f.Mult)));
        }
        return y;
    }
    // the posts written; y and `on` become what a player reads back
    void EncodeFloor(BitWriter w, Floor f, int[] y, bool[] on)
    {
        int n = y.Length;
        var val = new int[n];
        on[0] = on[1] = true;
        for (int p = 2; p < n; p++)
        {
            int pred = f.Predict(y, p), up = f.Range - pred, room = Math.Min(up, pred), d = y[p] - pred;
            if (Math.Abs(d) < 1)
            {
                y[p] = pred;
                continue;
            }
            if (d > 0)
                val[p] = d < room ? d * 2 : d + room;
            else
                val[p] = -d <= room ? -d * 2 - 1 : -d + room - 1;
            if (d > 0 && d >= room && up <= pred || d < 0 && -d > room && up > pred) throw Bad("floor value");
            on[f.Low[p]] = on[f.High[p]] = on[p] = true;
        }
        int bits = Ilog((uint)(f.Range - 1)), at = 2;
        w.Write((uint)y[0], bits);
        w.Write((uint)y[1], bits);
        foreach (int k in f.PartClass)
        {
            int sub = f.Sub[k], cval = 0;
            var pick = new int[f.Dim[k]];
            for (int j = 0; j < pick.Length; j++)
            {
                int best = -1, cost = int.MaxValue;
                for (int s = 0; s < 1 << sub; s++)
                {
                    int b = f.Books[k][s], v = val[at + j];
                    int bitsNow = b < 0                                         ? (v == 0 ? 0 : int.MaxValue)
                                  : v < books[b].Entries && books[b].Len[v] > 0 ? books[b].Len[v]
                                                                                : int.MaxValue;
                    if (bitsNow >= cost) continue;
                    // (the combination with the ones before must have a codeword in the class's book)
                    if (sub > 0 && j == pick.Length - 1 && books[f.Master[k]].Len[cval | s << j * sub] == 0) continue;
                    cost = bitsNow;
                    best = s;
                }
                if (best < 0) throw Bad("floor codeword");
                pick[j] = best;
                cval |= best << j * sub;
            }
            if (sub > 0) books[f.Master[k]].Encode(w, cval);
            for (int j = 0; j < pick.Length; j++, at++)
            {
                int b = f.Books[k][pick[j]];
                if (b >= 0) books[b].Encode(w, val[at]);
            }
        }
    }
    const float BitWeight = 0.12f;  // one bit against squared error in floor steps (6 dB a bit at 1/12)
    void EncodeResidue(BitWriter w, Residue res, int[] ch, bool[] used, float[][] vec, int n2)
    {
        bool two = res.Type == 2;
        if (two && !ch.Any(c => used[c])) return;
        int vectors = two ? 1 : ch.Length, len = two ? n2 * ch.Length : n2;
        int parts = Math.Max(0, Math.Min(res.End, len) - Math.Min(res.Begin, len)) / res.Size;
        var cb = books[res.ClassBook];
        var cls = new int[vectors, parts + cb.Dim];
        var entries = new int [vectors, parts][][];
        var tmp = new float[res.Size];
        for (int j = 0; j < vectors; j++)
        {
            float[] v = vec[two ? 0 : ch[j]];
            if (two)
            {
                v = new float[len];
                for (int c = 0; c < ch.Length; c++)
                    for (int k = 0; k < n2; k++) v[k * ch.Length + c] = vec[ch[c]][k];
            }
            else if (!used[ch[j]])
                continue;
            for (int p = 0; p < parts; p++)
            {
                float best = float.MaxValue;
                for (int c = 0; c < res.Classes; c++)
                {
                    Array.Copy(v, res.Begin + p * res.Size, tmp, 0, res.Size);
                    var got = new int [8][];
                    int bits = 0;
                    for (int s = 0; s < 8; s++)
                    {
                        if (res.Books[c][s] < 0) continue;
                        var bk = books[res.Books[c][s]];
                        got[s] = new int[res.Size / bk.Dim];
                        for (int q = 0; q < got[s].Length; q++)
                        {
                            int e = got[s][q] = bk.Nearest(tmp, q * bk.Dim);
                            bits += bk.Len[e];
                            for (int d = 0; d < bk.Dim; d++) tmp[q * bk.Dim + d] -= bk.Vec[e * bk.Dim + d];
                        }
                    }
                    float cost = bits * BitWeight;
                    foreach (float t in tmp) cost += t * t;
                    if (cost >= best) continue;
                    best = cost;
                    cls[j, p] = c;
                    entries[j, p] = got;
                }
            }
        }
        for (int pass = 0; pass < 8; pass++)
            for (int p = 0; p < parts;)
            {
                if (pass == 0)
                    for (int j = 0; j < vectors; j++)
                    {
                        if (!two && !used[ch[j]]) continue;
                        int t = 0;
                        for (int i = 0; i < cb.Dim; i++) t = t * res.Classes + cls[j, p + i];
                        if (cb.Len[t] == 0) throw Bad("class codeword");
                        cb.Encode(w, t);
                    }
                for (int i = 0; i < cb.Dim && p < parts; i++, p++)
                    for (int j = 0; j < vectors; j++)
                    {
                        if (!two && !used[ch[j]]) continue;
                        int b = res.Books[cls[j, p]][pass];
                        if (b < 0) continue;
                        foreach (int e in entries[j, p][pass]) books[b].Encode(w, e);
                    }
            }
    }
    byte[] EncodePacket(int i, float[][] spec, double offset)
    {
        int n2 = size[i] / 2;
        var w = new BitWriter();
        w.Bit(0);
        w.Write((uint)mode[i], Ilog((uint)(modeLong.Length - 1)));
        if (modeLong[mode[i]])
        {
            w.Bit(prevLong[i]);
            w.Bit(nextLong[i]);
        }
        var map = mappings[modeMap[mode[i]]];
        var vec = new float [Channels][];
        var used = new bool[Channels];
        for (int c = 0; c < Channels; c++)
        {
            var f = floors[map.FloorOf[map.Mux[c]]];
            vec[c] = new float[n2];
            var y = FloorPosts(f, spec[c], offset);
            used[c] = y != null;
            w.Bit(used[c] ? 1 : 0);
            if (!used[c]) continue;
            var on = new bool[y.Length];
            EncodeFloor(w, f, y, on);
            var curve = f.Curve(y, on, n2);
            for (int k = 0; k < n2; k++) vec[c][k] = spec[c][k] / curve[k];
        }
        for (int s = 0; s < map.Mag.Length; s++)
        {
            int m = map.Mag[s], a = map.Ang[s];
            if (used[m] || used[a]) used[m] = used[a] = true;
            for (int k = 0; k < n2; k++)
            {
                float l = vec[m][k], r = vec[a][k];
                if (Math.Abs(l) > Math.Abs(r))
                    vec[a][k] = l > 0 ? l - r : r - l;
                else
                {
                    vec[m][k] = r;
                    vec[a][k] = r > 0 ? l - r : r - l;
                }
            }
        }
        for (int s = 0; s < map.ResidueOf.Length; s++)
        {
            var ch = Enumerable.Range(0, Channels).Where(c => map.Mux[c] == s).ToArray();
            EncodeResidue(w, residues[map.ResidueOf[s]], ch, used, vec, n2);
        }
        return w.ToArray();
    }

    // The stream with the sound of each range [from, to) replaced by pcm (its sample 0 is `origin`, which must leave a
    // block of room on both sides), in at most `capacity` bytes: the best quality that fits.
    public byte[] Replace(float[][] pcm, long origin, long[][] ranges, int capacity, Action<double> progress)
    {
        var touched = new List<int>();
        for (int i = 0; i < packets.Count; i++)
            if (size[i] > 0 && ranges.Any(x => centre[i] + size[i] / 2 > x[0] && centre[i] - size[i] / 2 < x[1]))
                touched.Add(i);
        var specs = new float [touched.Count][][];
        System.Threading.Tasks.Parallel.For(0, touched.Count,
                                            q =>
                                            {
                                                int i = touched[q], n = size[i];
                                                var w = Window(i);
                                                long s0 = centre[i] - n / 2 - origin;
                                                specs[q] = new float [Channels][];
                                                for (int c = 0; c < Channels; c++)
                                                {
                                                    var x = new double[n];
                                                    for (int s = 0; s < n; s++)
                                                        if (s0 + s >= 0 && s0 + s < pcm[c].Length)
                                                            x[s] = pcm[c][s0 + s] * w[s];
                                                    specs[q][c] = Transform(n).Forward(x);
                                                }
                                            });
        byte[] best = null;
        double low = -30, high = 24;
        const int Tries = 8;
        for (int t = 0; t < Tries; t++)
        {
            double offset = (low + high) / 2;
            var made = new byte[touched.Count][];
            System.Threading.Tasks.Parallel.For(0, touched.Count,
                                                q => made[q] = EncodePacket(touched[q], specs[q], offset));
            var now = new List<byte[]>(packets);
            for (int q = 0; q < made.Length; q++) now[touched[q]] = made[q];
            var o = Write(now, touched[0]);
            if (o.Length <= capacity)
            {
                best = o;
                high = offset;
            }
            else
                low = offset;
            progress?.Invoke((t + 1.0) / Tries);
        }
        if (best == null) throw Bad("no room");
        return best;
    }
    // the pages before the first changed packet as they were, the others made again (libogg's way: a page closes once it
    // holds 4 KB)
    byte[] Write(List<byte[]> all, int changed)
    {
        int keep = 0;
        while (keep + 1 < pages.Count && pages[keep + 1].EndPacket <= changed) keep++;
        while (keep > 0 && all.Count > 0 && ogg[pages[keep].At + pages[keep].Header - 1] == 255) keep--;
        var o = new MemoryStream();
        int end = pages[keep].At + pages[keep].Size;
        o.Write(ogg, 0, end);
        uint serial = BitConverter.ToUInt32(ogg, 14), seq = BitConverter.ToUInt32(ogg, pages[keep].At + 18) + 1;
        var lace = new List<byte>();
        var body = new MemoryStream();
        long granule = -1;
        bool cont = false;
        void Flush(bool last)
        {
            var h = new byte[27 + lace.Count];
            h[0] = (byte)'O';
            h[1] = h[2] = (byte)'g';
            h[3] = (byte)'S';
            h[5] = (byte)((cont ? 1 : 0) | (last ? 4 : 0));
            BitConverter.GetBytes(granule).CopyTo(h, 6);
            BitConverter.GetBytes(serial).CopyTo(h, 14);
            BitConverter.GetBytes(seq++).CopyTo(h, 18);
            h[26] = (byte)lace.Count;
            lace.CopyTo(h, 27);
            var b = body.ToArray();
            BitConverter.GetBytes(Crc(b, Crc(h, 0))).CopyTo(h, 22);
            o.Write(h, 0, h.Length);
            o.Write(b, 0, b.Length);
            cont = lace[lace.Count - 1] == 255;
            lace.Clear();
            body = new MemoryStream();
            granule = -1;
        }
        for (int i = pages[keep].EndPacket; i < all.Count; i++)
        {
            var p = all[i];
            bool last = i == all.Count - 1;
            for (int at = 0;; at += 255)
            {
                int n = Math.Min(255, p.Length - at);
                lace.Add((byte)n);
                body.Write(p, at, n);
                if (n < 255) break;
                if (lace.Count == 255) Flush(false);
            }
            granule = last ? Samples : centre[i];
            if (last || body.Length > 4096 || lace.Count == 255) Flush(last);
        }
        return o.ToArray();
    }
    static readonly uint[] CrcTable = Enumerable.Range(0, 256)
                                          .Select(i =>
                                                  {
                                                      uint r = (uint)i << 24;
                                                      for (int k = 0; k < 8; k++)
                                                          r = (r & 0x80000000u) != 0 ? r << 1 ^ 0x04C11DB7u : r << 1;
                                                      return r;
                                                  })
                                          .ToArray();
    static uint Crc(byte[] d, uint r)
    {
        foreach (byte b in d) r = r << 8 ^ CrcTable[r >> 24 ^ b];
        return r;
    }

    // when (1/300 s) playback reaches each 8192-byte piece of a stream: the last whole page's position before it
    public static Func<int, double> PieceTimes(byte[] ogg, int rate)
    {
        var ends = new List<int>();
        var gran = new List<long>();
        for (int p = 0; p + 27 <= ogg.Length && ogg[p] == 'O';)
        {
            int ns = ogg[p + 26], n = 27 + ns;
            for (int i = 0; i < ns; i++) n += ogg[p + 27 + i];
            gran.Add(BitConverter.ToInt64(ogg, p + 6));
            ends.Add(p += n);
        }
        return at =>
        {
            long prev = 0;
            for (int i = 0; i < ends.Count && ends[i] <= at; i++)
                if (gran[i] >= 0) prev = gran[i];
            return prev * 300.0 / rate;
        };
    }
}
