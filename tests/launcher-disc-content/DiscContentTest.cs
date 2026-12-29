// The discs DiscCheck knows by content: every version of an edition's disc is that edition's, and only its own disc.
using System;

static class DiscContentTest
{
    static int s_failed, s_checks;
    static void Is(string what, bool ok)
    {
        s_checks++;
        if (ok) return;
        Console.Error.WriteLine("FAIL " + what);
        s_failed++;
    }

    static int Main()
    {
        const string ko1v11 = "67c3f4a983e5fe94198112adaaeac7e8b7fdfd248a6f302e5cf47eaaf610ab1d",
                     ko2v11 = "d3ea7ea15da8645e28e380550841cdb73199597d3533b84b7ab13d28efcf11f8",
                     ko1v12 = "adda1d3586b82a59221b8a2eb31634cc6da7b833222a9b30efd6fa175211e5f5",
                     ko2v12 = "e9f950a22c366fc268ec07db9010bb6e04d58b5b9953178c103c569011e8dc6c",
                     jap1 = "f286fcd18e067bc948d91660828e9bc883f795880cca3115df7006d118949039";
        foreach (string c in new[] { ko1v11, ko1v12 })
        {
            Is("disc 1 " + c, DiscCheck.IsContent("KO", 1, c) && DiscCheck.RegionOf(c) == "KO");
            Is("disc 1 as disc 2 " + c, !DiscCheck.IsContent("KO", 2, c));
            Is("disc 1 as Japan's " + c, !DiscCheck.IsContent("JAP", 1, c));
        }
        foreach (string c in new[] { ko2v11, ko2v12 })
            Is("disc 2 " + c, DiscCheck.IsContent("KO", 2, c) && !DiscCheck.IsContent("KO", 1, c) &&
                                  DiscCheck.RegionOf(c) == "KO");
        Is("Japan", DiscCheck.IsContent("JAP", 1, jap1) && !DiscCheck.IsContent("KO", 1, jap1) &&
                        DiscCheck.RegionOf(jap1) == "JAP");
        string other = new string('0', 64);
        Is("unknown", !DiscCheck.IsContent("KO", 1, other) && DiscCheck.RegionOf(other) == null &&
                          DiscCheck.KnownName(other) == null);
        Console.WriteLine(s_checks + " checks, " + s_failed + " fail");
        return s_failed == 0 ? 0 : 1;
    }
}
