// MGSTT 2.1 - (tests) whether every text fits where it is drawn, in each language: the functions that draw text say here
// what they were given and the room for it, and tests/launcher-language looks at what did not fit. A release has no call
// to any of this.
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Linq;
using System.Windows.Forms;

static class TextFit
{
    public static readonly HashSet<string> Cut = new HashSet<string>();
    public static readonly HashSet<string> Drawn = new HashSet<string>();
    public static float[] Columns = {
        float.MaxValue
    };  // where each column of the window ends: a line stays in its own

    [Conditional("MGSTT_TESTS")]
    public static void Box(Graphics g, string s, Font f, SizeF room, StringFormat how = null)
    {
        Drawn.Add(s);
        g.MeasureString(s, f, room, how ?? StringFormat.GenericDefault, out int shown, out int lines);
        if (shown < s.TrimEnd().Length) Cut.Add(s);
    }
    [Conditional("MGSTT_TESTS")]
    public static void Line(Graphics g, string s, Font f, float x, float room = 0)
    {
        Drawn.Add(s);
        float w = g.MeasureString(s, f, PointF.Empty, StringFormat.GenericTypographic).Width;
        if (room > 0 ? w > room + 1 : x + w > Columns.First(end => end > x)) Cut.Add(s);
    }
    [Conditional("MGSTT_TESTS")]
    public static void Label(Graphics g, string s, Font f, Size room, TextFormatFlags how)
    {
        Drawn.Add(s);
        if (TextRenderer.MeasureText(g, s, f, room, how & ~TextFormatFlags.EndEllipsis).Width > room.Width) Cut.Add(s);
    }
}
