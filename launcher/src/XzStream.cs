// The packs in xz are written in blocks that say their sizes (xz -T), so several can be opened side by side: liblzma does
// that (lzma_stream_decoder_mt, 5.4 on), xzdec.exe goes one block at a time. This is the library xzdec.exe itself loads, in
// the installer's tools folder. Whatever is missing for it (the library, 64 bits), Open gives null and xzdec.exe does it.
using System;
using System.IO;
using System.Runtime.InteropServices;

sealed class XzStream : Stream
{
    [StructLayout(LayoutKind.Sequential)]
    struct State  // lzma_stream
    {
        public IntPtr nextIn;
        public UIntPtr availIn;
        public ulong totalIn;
        public IntPtr nextOut;
        public UIntPtr availOut;
        public ulong totalOut;
        public IntPtr allocator, inside, r1, r2, r3, r4;
        public ulong seek, r5;
        public UIntPtr r6, r7;
        public int r8, r9;
    }
    [StructLayout(LayoutKind.Sequential)]
    struct Options  // lzma_mt
    {
        public uint flags, threads;
        public ulong blockSize;
        public uint timeout, preset;
        public IntPtr filters;
        public int check, r1, r2, r3;
        public uint r4, r5, r6, r7;
        public ulong limitThreading, limitStop, r8, r9;
        public IntPtr r10, r11, r12, r13;
    }
    const string Library = "liblzma-5.dll";
    const uint Concatenated = 0x08;
    const int Run = 0, Finish = 3, Ok = 0, End = 1;
    [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern IntPtr LoadLibraryW(string path);
    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    static extern int lzma_stream_decoder_mt(IntPtr stream, ref Options options);
    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    static extern int lzma_code(IntPtr stream, int action);
    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    static extern void lzma_end(IntPtr stream);
    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    static extern ulong lzma_physmem();

    readonly Stream source;
    readonly byte[] input = new byte[1 << 22];
    GCHandle held;
    IntPtr state;  // (one place in memory for its whole life: the library keeps its address)
    bool ended, over;

    XzStream(Stream from) { source = from; }

    // threads as the processor has, up to eight; the memory they take together up to a quarter of the computer's
    // (a block is held whole, open and closed: fewer of them side by side where there is less)
    public static Stream Open(Stream from, string tools)
    {
        if (!Environment.Is64BitProcess || Environment.GetEnvironmentVariable("MGSTT_INSTALL_XZDEC") == "1") return null;
        var x = new XzStream(from);
        try
        {
            if (LoadLibraryW(Path.Combine(tools, Library)) == IntPtr.Zero) return null;
            ulong memory = lzma_physmem();
            var how = new Options { flags = Concatenated, threads = (uint)Math.Max(1, Math.Min(8, Environment.ProcessorCount)),
                                    limitThreading = Math.Max(256UL << 20, Math.Min(memory / 4, 2560UL << 20)),
                                    limitStop = ulong.MaxValue };
            x.state = Marshal.AllocHGlobal(Marshal.SizeOf(typeof(State)));
            Marshal.StructureToPtr(new State(), x.state, false);
            x.held = GCHandle.Alloc(x.input, GCHandleType.Pinned);
            if (lzma_stream_decoder_mt(x.state, ref how) == Ok) return x;
        }
        catch (Exception e) when (e is DllNotFoundException || e is EntryPointNotFoundException || e is BadImageFormatException)
        {
            Err.Ignore(e);
        }
        x.Free();
        return null;
    }

    public override int Read(byte[] buffer, int offset, int count)
    {
        if (over || count <= 0) return 0;
        var to = GCHandle.Alloc(buffer, GCHandleType.Pinned);
        try
        {
            var s = (State)Marshal.PtrToStructure(state, typeof(State));
            s.nextOut = to.AddrOfPinnedObject() + offset;
            s.availOut = (UIntPtr)(uint)count;
            for (;;)
            {
                if (s.availIn == UIntPtr.Zero && !ended)
                {
                    int n = source.Read(input, 0, input.Length);
                    ended = n <= 0;
                    s.nextIn = held.AddrOfPinnedObject();
                    s.availIn = (UIntPtr)(uint)Math.Max(0, n);
                }
                Marshal.StructureToPtr(s, state, false);
                int r = lzma_code(state, ended ? Finish : Run);
                s = (State)Marshal.PtrToStructure(state, typeof(State));
                int got = count - (int)s.availOut;
                if (r == End) over = true;
                else if (r != Ok) throw new InvalidDataException("xz: " + r);
                if (got > 0 || over) return got;
            }
        }
        finally
        {
            to.Free();
        }
    }

    void Free()
    {
        if (state != IntPtr.Zero)
        {
            lzma_end(state);
            Marshal.FreeHGlobal(state);
            state = IntPtr.Zero;
        }
        if (held.IsAllocated) held.Free();
    }
    protected override void Dispose(bool disposing)
    {
        over = true;
        Free();
        if (disposing) source.Dispose();
        base.Dispose(disposing);
    }
    public override bool CanRead => true;
    public override bool CanSeek => false;
    public override bool CanWrite => false;
    public override long Length => throw new NotSupportedException();
    public override long Position
    {
        get => throw new NotSupportedException();
        set => throw new NotSupportedException();
    }
    public override void Flush() { }
    public override long Seek(long offset, SeekOrigin origin) => throw new NotSupportedException();
    public override void SetLength(long value) => throw new NotSupportedException();
    public override void Write(byte[] buffer, int offset, int count) => throw new NotSupportedException();
}
