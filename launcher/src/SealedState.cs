// MGSTT 2.1 - a save state inside a report. A state is the whole memory of the game at that moment, and what is attached
// to a GitHub issue is public: so it goes sealed, and only the project can open it (its private key is not here).
// The sealed file: "MGSSEAL1", the length of the next field (2 bytes), the AES and MAC keys under RSA-OAEP-SHA256, the
// IV (16), the state under AES-256-CBC, and the HMAC-SHA256 of all of it (32).
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;

static class SealedState
{
    static readonly byte[] Magic = Encoding.ASCII.GetBytes("MGSSEAL1");
    const string Modulus = "6DBIaOvHDJttMZvJAcVSC37zeJNxq2QeyhKY5VAgSie4WruMxAEqTCd6qUryzHQ6d3goVmF99QmqehsAfw8GPwBz" +
                           "rthX9afrHdIhW5wfQNdWd2h0/y8r39/V3LA+SA2EEcP5bhx/E43ee5C/QDEMPnky1XUOReaK6KsXQzwFi1AvZBQg" +
                           "kqBiRwmks7yHlE6Eb5cu7deJxHNMvhabAWMIo8ku6Dj5vUBIH7K3LjmwYK9q4p0C7g2G7kgj9sp7r/uzeMLRAt9W" +
                           "Lmft5zzJCklFs+LwPWjRsJj8bqiZm+DtQZFVUrQi4b+fpdLEzBitd9lfDlDCL8/r9EoOgwXPu2OWNSJ8FOj1gDhJ" +
                           "ywtsMonAHh3VDtjqJvM+bmR8O8/9i0ottAEQrMIX6cB14+OkVlI4E4jKiSB/C9g1mC5HlOUXG/kuB9p+Lzq6MCQg" +
                           "xvtYM6YM7M0J+OjwrNYvHRQqaRz0KER3/RwD2/6aAF6iZ4FFqe54mbGNM7phGEfBNf+F137R";

    public static byte[] Seal(byte[] data) => Seal(data, Convert.FromBase64String(Modulus), new byte[] { 1, 0, 1 });

    public static byte[] Seal(byte[] data, byte[] modulus, byte[] exponent)
    {
        using (var rsa = new RSACng()) using (var aes = Aes.Create()) using (var rng = RandomNumberGenerator.Create())
        {
            rsa.ImportParameters(new RSAParameters { Modulus = modulus, Exponent = exponent });
            var keys = new byte[64];
            rng.GetBytes(keys);
            aes.KeySize = 256;
            aes.Key = keys.Take(32).ToArray();
            aes.GenerateIV();
            var wrapped = rsa.Encrypt(keys, RSAEncryptionPadding.OaepSHA256);
            using (var o = new MemoryStream(data.Length + 1024))
            {
                o.Write(Magic, 0, Magic.Length);
                o.WriteByte((byte)(wrapped.Length >> 8));
                o.WriteByte((byte)wrapped.Length);
                o.Write(wrapped, 0, wrapped.Length);
                o.Write(aes.IV, 0, 16);
                using (var e = aes.CreateEncryptor())
                {
                    var c = e.TransformFinalBlock(data, 0, data.Length);
                    o.Write(c, 0, c.Length);
                }
                using (var mac = new HMACSHA256(keys.Skip(32).ToArray()))
                {
                    var t = mac.ComputeHash(o.GetBuffer(), 0, (int)o.Length);
                    o.Write(t, 0, t.Length);
                }
                return o.ToArray();
            }
        }
    }

    // the sealed file in pieces: the first as long as what is left of a file, the others as long as a file may be
    public static List<byte[]> Split(byte[] data, int first, int rest)
    {
        var l = new List<byte[]>();
        for (int at = 0; at < data.Length;)
        {
            int n = Math.Min(data.Length - at, l.Count == 0 ? first : rest);
            var p = new byte[n];
            Buffer.BlockCopy(data, at, p, 0, n);
            l.Add(p);
            at += n;
        }
        return l;
    }
}
