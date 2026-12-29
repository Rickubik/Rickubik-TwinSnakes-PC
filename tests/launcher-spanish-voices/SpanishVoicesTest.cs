// The Spanish lines' importer without any disc: what it refuses, and that a refusal changes nothing.
// MGSTT_ES_DISC=<the player's .cue or .bin> and MGSTT_ES_DEMO=<voice-es's demo.dat>: the whole import too.
using System;
using System.IO;
using System.Linq;

static class SpanishVoicesTest
{
    static int failed, checks;
    static void Is(string what, object got, object want)
    {
        checks++;
        if (Equals(got, want)) return;
        failed++;
        Console.WriteLine("FAIL " + what + ": " + got + ", expected " + want);
    }
    static int CodeOf(Action a)
    {
        try
        {
            a();
            return 0;
        }
        catch (Exception e)
        {
            return Err.CodeOf(e);
        }
    }
    static int Main(string[] args)
    {
        string root = args[0], demo = Path.Combine(root, "rt", "mods", "voice-es", "disc1", "demo.dat");
        Directory.CreateDirectory(Path.GetDirectoryName(demo));
        Directory.CreateDirectory(Path.Combine(root, "Data", "Config"));
        Is("no mod", SpanishVoices.Check(root, "PAL"), SpanishVoices.State.NoMod);
        Is("America", SpanishVoices.Check(root, "USA"), SpanishVoices.State.OtherEdition);
        File.WriteAllBytes(demo, new byte[4096]);
        Is("another demo.dat", SpanishVoices.Check(root, "PAL"), SpanishVoices.State.NoMod);
        Is("import without the mod", CodeOf(() => SpanishVoices.Import(root, "PAL", demo, null)), 504);
        Is("import in America", CodeOf(() => SpanishVoices.Import(root, "USA", demo, null)), 505);
        Is("damaged stream", CodeOf(() => new VorbisScene(new byte[64])), 304);
        foreach (string code in Lang.Codes)
        {
            Lang.Code = code;
            foreach (string s in new[] { SpanishVoices.NotRaw, SpanishVoices.WrongDisc, SpanishVoices.Disc2,
                                         SpanishVoices.Damaged, SpanishVoices.NoMod, SpanishVoices.Edition,
                                         SpanishVoices.Failed })
                Is(code + " text", code == "pt-br" || Lang.S(s) != s, true);
        }
        string disc = Environment.GetEnvironmentVariable("MGSTT_ES_DISC"),
               from = Environment.GetEnvironmentVariable("MGSTT_ES_DEMO");
        if (!string.IsNullOrEmpty(disc) && !string.IsNullOrEmpty(from))
        {
            File.Copy(from, demo, true);
            Is("ready", SpanishVoices.Check(root, "PAL"), SpanishVoices.State.Ready);
            Is("not a disc", CodeOf(() => SpanishVoices.Import(root, "PAL", demo, null)), 501);
            Is("still ready", SpanishVoices.Check(root, "PAL"), SpanishVoices.State.Ready);
            Is("import", CodeOf(() => SpanishVoices.Import(root, "PAL", disc, null)), 0);
            Is("done", SpanishVoices.Check(root, "PAL"), SpanishVoices.State.Done);
            Is("size", new FileInfo(demo).Length, new FileInfo(from).Length);
        }
        Console.WriteLine(checks + " checks, " + failed + " fail");
        return failed;
    }
}
