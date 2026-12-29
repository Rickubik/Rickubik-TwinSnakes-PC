// The launcher's gate to its own keys (launcher/src/Env.cs): nothing without MGSTT_DEV
using System;

static class EnvironmentTest
{
    static int checks, failures;
    static void Check(bool ok, string what)
    {
        checks++;
        if (ok) return;
        failures++;
        Console.WriteLine("FAIL " + what);
    }

    static int Main()
    {
        foreach (string name in new[] { "MGSTT_UPDATE", "MGSTT_UPDATE_URL", "MGSTT_UPDATE_ALLOW_FILE",
                                        "MGSTT_OFFSCREEN", "MGSTT_UI_LANG" })
        {
            string before = Environment.GetEnvironmentVariable(name);
            Environment.SetEnvironmentVariable(name, "1");
            Check(Env.Get(name, false) == null, name + " is nothing without MGSTT_DEV");
            Check(Env.Get(name, true) == "1", name + " is there with it");
            Check(Env.On(name), name + ", as the tests start with MGSTT_DEV=1");
            Environment.SetEnvironmentVariable(name, before);
        }
        foreach (string no in new[] { null, "", "0" }) Check(!Env.Allows(no), "MGSTT_DEV as \"" + no + "\" is no yes");
        foreach (string yes in new[] { "1", "true" }) Check(Env.Allows(yes), "MGSTT_DEV as \"" + yes + "\" is one");
        Console.WriteLine(checks + " checks, " + failures + " fail");
        return failures == 0 ? 0 : 1;
    }
}
