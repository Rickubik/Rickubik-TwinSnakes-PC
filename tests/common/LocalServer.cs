using System;
using System.Collections.Generic;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;

// A server on this computer for the tests of what the launcher downloads: one answer per connection. Cut: bytes sent
// before the line drops (0: all); Reset: it drops with a reset; Ranges: whether it resumes; Dead: it answers nothing;
// Spoil: how many answers come with a wrong byte.
sealed class LocalServer : IDisposable
{
    readonly TcpListener l = new TcpListener(IPAddress.Loopback, 0);
    public byte[] Data;
    public int Cut, Spoil, Refuse;  // Refuse: the status it answers with instead
    public bool Ranges = true, Dead, Reset;
    public long Sent;
    public int Asked;
    public readonly List<long> From = new List<long>();
    public string Url => "http://127.0.0.1:" + ((IPEndPoint)l.LocalEndpoint).Port;
    public LocalServer()
    {
        l.Start();
        new Thread(() =>
                   {
                       try
                       {
                           for (;;) Answer(l.AcceptTcpClient());
                       }
                       catch (SocketException)
                       {
                       }  // (stopped)
                       catch (ObjectDisposedException)
                       {
                       }
                   }) { IsBackground = true }
            .Start();
    }
    void Answer(TcpClient c)
    {
        using (c)
            try
            {
                var s = c.GetStream();
                var sb = new StringBuilder();
                for (int b; !sb.ToString().EndsWith("\r\n\r\n", StringComparison.Ordinal) && (b = s.ReadByte()) >= 0;)
                    sb.Append((char)b);
                Asked++;
                if (Dead) return;
                if (Refuse > 0)
                {
                    From.Add(-1);
                    var no = Encoding.ASCII.GetBytes("HTTP/1.1 " + Refuse + " No\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                    s.Write(no, 0, no.Length);
                    return;
                }
                var m = Regex.Match(sb.ToString(), @"Range: bytes=(\d+)-");
                long from = m.Success && Ranges ? long.Parse(m.Groups[1].Value) : 0;
                From.Add(from);
                string h = (from > 0 ? "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " + from + "-" +
                                           (Data.Length - 1) + "/" + Data.Length
                                     : "HTTP/1.1 200 OK") +
                           "\r\nContent-Length: " + (Data.Length - from) + "\r\nConnection: close\r\n\r\n";
                var hb = Encoding.ASCII.GetBytes(h);
                s.Write(hb, 0, hb.Length);
                int n = (int)(Data.Length - from);
                if (Cut > 0) n = Math.Min(n, Cut);
                var body = Data;
                if (Spoil-- > 0)
                {
                    body = (byte[])Data.Clone();
                    body[from] ^= 255;
                }
                s.Write(body, (int)from, n);
                Sent += n;
                s.Flush();
                if (Reset)
                {
                    Thread.Sleep(150);  // (what was sent has been read)
                    c.LingerState = new LingerOption(true, 0);
                }
            }
            catch (IOException)
            {
            }  // (the other side has gone)
    }
    public void Dispose() => l.Stop();
}
