using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Collections.Generic;
class SaveTest
{
    static int fail = 0, pass = 0;
    static void Check(string name, Action a)
    {
        try
        {
            a();
            pass++;
            Console.WriteLine("PASS " + name);
        }
        catch (Exception e)
        {
            fail++;
            Console.WriteLine("FAIL " + name + " " + e.GetType().Name + " " + e.Message);
        }
    }
    static void Require(bool b)
    {
        if (!b) throw new Exception("assertion failed");
    }
    static byte[] Make(char region, int marker, bool badComment = false)
    {
        var main = new byte[region == 'E' ? 0x1B64 : 0x1B68];
        main[0] = (byte)marker;
        var second = new byte[0x1C00];
        second[0] = 42;
        var method = typeof(SaveImport).GetMethod("WriteSave", BindingFlags.Static | BindingFlags.NonPublic);
        var data = (byte[])method.Invoke(null, new object[] { new byte[0x6000], region, main, second });
        var g = new byte[0x6040];
        System.Text.Encoding.ASCII.GetBytes("GGS" + region + "A4").CopyTo(g, 0);
        System.Text.Encoding.ASCII.GetBytes("gN01test").CopyTo(g, 8);
        g[0x39] = 3;
        if (badComment)
        {
            g[0x3c] = 255;
            g[0x3d] = 255;
            g[0x3e] = 255;
            g[0x3f] = 240;
        }
        data.CopyTo(g, 64);
        return g;
    }
    static CardSave Read(string root, char reg, int marker)
    {
        string p = Path.Combine(root, "test.gci");
        File.WriteAllBytes(p, Make(reg, marker));
        return SaveImport.ReadFile(p).Single();
    }
    static int Main(string[] args)
    {
        var root = args[0];
        Directory.CreateDirectory(root);
        Check("truncated SAV 129..191", () =>
                                        {
                                            for (int n = 129; n < 192; n++)
                                            {
                                                string p = Path.Combine(root, "short.sav");
                                                File.WriteAllBytes(p, new byte[n]);
                                                Require(SaveImport.ReadFile(p).Count == 0);
                                            }
                                        });
        Check("overflow comment offset", () =>
                                         {
                                             string p = Path.Combine(root, "comment.gci");
                                             File.WriteAllBytes(p, Make('E', 1, true));
                                             var s = SaveImport.ReadFile(p).Single();
                                             Require(s.Ok && s.Line2 == "");
                                         });
        foreach (char a in "EPJ")
            foreach (char b in "EPJ")
                Check("convert " + a + " -> " + b, () =>
                                                   {
                                                       var s = Read(root, a, 1);
                                                       Require(s.Ok);
                                                       var p = Path.Combine(root, "converted.gci");
                                                       File.WriteAllBytes(p, SaveImport.Convert(s, b));
                                                       var t = SaveImport.ReadFile(p).Single();
                                                       Require(t.Ok && t.Region == b);
                                                   });
        Check("CRC rejection", () =>
                               {
                                   string p = Path.Combine(root, "bad.gci");
                                   var b = Make('E', 1);
                                   b[0x2040 + 80] ^= 1;
                                   File.WriteAllBytes(p, b);
                                   Require(!SaveImport.ReadFile(p).Single().Ok);
                               });
        Check("import duplicate and backup uniqueness",
              () =>
              {
                  string profile = Path.Combine(root, "profile");
                  var a = SaveImport.Import(profile, 'E', new[] { Read(root, 'P', 1) });
                  Require(a.Added == 1);
                  var before = File.ReadAllBytes(a.Card);
                  var same = SaveImport.Import(profile, 'E', new[] { Read(root, 'P', 1) });
                  Require(same.Same == 1 && !same.Changed);
                  var b = SaveImport.Import(profile, 'E', new[] { Read(root, 'P', 2) });
                  Require(b.Replaced == 1 && File.ReadAllBytes(b.Backup).SequenceEqual(before));
                  var middle = File.ReadAllBytes(b.Card);
                  var c = SaveImport.Import(profile, 'E', new[] { Read(root, 'P', 3) });
                  Require(c.Replaced == 1 && b.Backup != c.Backup &&
                          File.ReadAllBytes(b.Backup).SequenceEqual(before) &&
                          File.ReadAllBytes(c.Backup).SequenceEqual(middle));
                  Require(SaveImport.ReadFile(c.Card).Single().Ok);
              });
        Console.WriteLine("TOTAL " + pass + " PASS " + fail + " FAIL");
        return fail == 0 ? 0 : 1;
    }
}