using System;
using System.Security.Cryptography;

static class Hash
{
    // SHA-256 as the manifests write it
    public static string Of(byte[] d)
    {
        using (var s = SHA256.Create()) return BitConverter.ToString(s.ComputeHash(d))
            .Replace("-", "")
            .ToLowerInvariant();
    }
}
