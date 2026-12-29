// The launcher's texts in its eight languages: every text the sources ask for is in the table, every one has its seven
// translations with the same places to fill in, and none is the Portuguese one left as it was.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Text.RegularExpressions;

class LanguageTest
{
    static int checks, failures;
    static void Is(bool ok, string what)
    {
        checks++;
        if (ok) return;
        failures++;
        Console.WriteLine("FAIL " + what);
    }
    static string Here([CallerFilePath] string file = "") => Path.GetDirectoryName(file);
    static string Holes(string s) =>
        string.Join(" ", Regex.Matches(s, @"\{\d+[^}]*\}").Cast<Match>().Select(m => m.Value).OrderBy(x => x));

    // the text of C#'s literals, one after another with + between them
    static string Text(string literals) => string.Concat(Regex.Matches(literals, "\"((?:[^\"\\\\]|\\\\.)*)\"")
                                                             .Cast<Match>()
                                                             .Select(m => Regex.Unescape(m.Groups[1].Value)));

    static int Main()
    {
        var table = (Dictionary<string, string[]>)typeof(Lang)
                        .GetField("T", BindingFlags.NonPublic | BindingFlags.Static)
                        .GetValue(null);
        foreach (var t in table)
        {
            Is(t.Value.Length == 7, "seven translations: " + t.Key);
            for (int i = 0; i < t.Value.Length; i++)
            {
                string code = Lang.Codes[i + 1], s = t.Value[i];
                Is(!string.IsNullOrWhiteSpace(s) && Holes(s) == Holes(t.Key), code + ": " + t.Key + " -> " + s);
                // (a sentence that is the same as in Portuguese was not translated; a word or a name may be)
                Is(s != t.Key || t.Key.Split(' ').Count(w => w.Any(char.IsLetter)) < 4,
                   code + ", left in Portuguese: " + t.Key);
                // (what ends in a space, or starts with one, has something put beside it)
                Is(s.EndsWith(" ") == t.Key.EndsWith(" ") || i >= 5, code + ", the space at the end: " + t.Key);
            }
        }
        const string literals = "((?:\"(?:[^\"\\\\]|\\\\.)*\"\\s*\\+?\\s*)+)";
        int asked = 0;
        // (a file given in the place of another: tests/run-launcher.ps1 -Instead)
        string instead = Environment.GetEnvironmentVariable("MGSTT_TEST_INSTEAD");
        foreach (string source in Directory.GetFiles(Path.Combine(Here(), "..", "..", "launcher", "src"), "*.cs"))
        {
            string file = !string.IsNullOrEmpty(instead) && Path.GetFileName(instead) == Path.GetFileName(source)
                              ? instead
                              : source;
            foreach (Match m in Regex.Matches(File.ReadAllText(file), @"Lang\s*\.\s*(?:S|F)\(\s*" + literals))
            {
                asked++;
                string text = Text(m.Groups[1].Value);
                Is(table.ContainsKey(text) || !text.Any(char.IsLetter),
                   Path.GetFileName(file) + ", in no language: " + text);
            }
        }
        Is(asked > 200, "the sources were read");
        Console.WriteLine(checks + " checks, " + failures + " fail; " + table.Count + " texts, " + asked + " places");
        return failures > 0 ? 1 : 0;
    }
}
