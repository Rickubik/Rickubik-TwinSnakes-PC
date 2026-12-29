// The launcher's own keys in the environment, through one gate: each is a test's or a diagnosis', and is there only with
// MGSTT_DEV=1 too, so nothing left in a player's environment changes the launcher (the game's: game/src/common/environment.h).
using System;

static class Env
{
    static readonly bool dev = Allows(Environment.GetEnvironmentVariable("MGSTT_DEV"));

    public static bool Allows(string development) => !string.IsNullOrEmpty(development) && development != "0";
    public static string Get(string name) => Get(name, dev);
    public static string Get(string name, bool development) => development ? Environment.GetEnvironmentVariable(name)
                                                                           : null;
    public static bool On(string name) => Get(name) == "1";
}
