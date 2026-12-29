using System;
using System.Drawing;

// The console's cube, drawn: three faces of nine stickers, x and y its corner, s its scale.
static class GameCube
{
    static readonly Color[] colors = { Color.FromArgb(42, 218, 212), Color.FromArgb(94, 225, 126),
                                       Color.FromArgb(159, 92, 235) };

    // still: a checkered pattern
    public static void Draw(Graphics g, float x, float y) => Faces(g, x, y, 1, .04f,
                                                                   (f, i, j) => 205 + (i + j) % 2 * 50);
    // with a light sweep travelling over the stickers
    public static void Draw(Graphics g, float x, float y, float s, double t) => Faces(
        g, x, y, s, .06f,
        (f, i, j) => (int)(185 + 60 * Math.Max(0, Math.Sin(t * 1.6 - (f * 3 + i + j) * 0.55)) + (i + j) % 2 * 10));

    static void Faces(Graphics g, float x, float y, float s, float gap, Func<int, int, int, int> alpha)
    {
        PointF P(float a, float b) => new PointF(x + a * s, y + b * s);
        PointF[][] faces = { new[] { P(0, 8), P(15, 0), P(30, 8), P(15, 16) },
                             new[] { P(0, 8), P(15, 16), P(15, 33), P(0, 25) },
                             new[] { P(15, 16), P(30, 8), P(30, 25), P(15, 33) } };
        for (int f = 0; f < 3; f++)
        {
            var q = faces[f];
            PointF At(float a, float b) => new PointF(q[0].X + (q[1].X - q[0].X) * a + (q[3].X - q[0].X) * b,
                                                      q[0].Y + (q[1].Y - q[0].Y) * a + (q[3].Y - q[0].Y) * b);
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++)
                {
                    float a0 = (i + gap) / 3, a1 = (i + 1 - gap) / 3, b0 = (j + gap) / 3, b1 = (j + 1 - gap) / 3;
                    using (var br = new SolidBrush(Color.FromArgb(Math.Min(255, alpha(f, i, j)), colors[f])))
                        g.FillPolygon(br, new[] { At(a0, b0), At(a1, b0), At(a1, b1), At(a0, b1) });
                }
        }
    }
}
