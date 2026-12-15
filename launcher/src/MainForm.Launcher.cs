// MGSTT 2.1 - the launcher's screen in the classic window.
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using System.Windows.Forms;

sealed partial class MainForm : Form
{
    void DrawLauncher(Graphics g, double t, float ease)
    {
        var r = Panel(g, ease);
        float x = r.X + 28, y = r.Y + 28, w = r.Width - 56;
        if (inst == null)
        {
            Txt(g, Lang.S("INSTALAÇÃO NÃO ENCONTRADA"), fHead, Color.FromArgb(255, 150, 150), x, y);
            Txt(g, Lang.S("Abra o launcher pela pasta onde o jogo foi instalado."), fBody, Scene.Ink, x, y + 30);
            return;
        }
        Txt(g, Lang.S("EDIÇÃO"), fSmall, Scene.Teal, x, y);
        y += 18;
        Txt(g, inst.region, fBig, Color.White, x - 2, y - 6);
        TextRight(g, RegionName(inst.region), fBody, Color.FromArgb(170, Scene.Ink), x + w, y + 18);
        y += 60;
        Txt(g, Lang.S("RENDERIZADOR"), fSmall, Scene.Teal, x, y);
        y += 20;
        Segment(g, "dx12", "DIRECTX 12", backend == "1", x, y, w / 2 - 5);
        Segment(g, "vk", "VULKAN", backend == "2", x + w / 2 + 5, y, w / 2 - 5);
        y += 58;
        Txt(g, Lang.S("IDIOMA"), fSmall, Scene.Teal, x, y);
        y += 20;
        int li = Math.Max(0, Array.IndexOf(LangCodes, language));
        Button(g, "langprev", new RectangleF(x, y, 40, 40), "‹", false, true);
        using (var path = Round(new RectangleF(x + 46, y, w - 92, 40), 6)) using (
            var b = new SolidBrush(Color.FromArgb(120, 10, 22, 26))) g.FillPath(b, path);
        TextCenter(g, LangNames[li], fBtn, Color.White, x + w / 2, y + 11);
        Button(g, "langnext", new RectangleF(x + w - 40, y, 40, 40), "›", false, true);
        y += 64;
        Button(g, "saves", new RectangleF(x, y, (w - 10) / 2, 38), Lang.S("PASTA DE SAVES"), false, true);
        Button(g, "licenses", new RectangleF(x + (w + 10) / 2, y, (w - 10) / 2, 38), Lang.S("LICENÇAS"), false, true);
        // play: big, with a slow pulse
        bool running = game != null;
        var pr = new RectangleF(x, r.Bottom - 96, w, 62);
        float pulse = running ? 0 : (float)(0.5 + 0.5 * Math.Sin(t * 2.4));
        using (var glow = new Pen(Color.FromArgb((int)(40 + 60 * pulse), Scene.Teal), 6f)) using (var gp = Round(pr, 8))
            g.DrawPath(glow, gp);
        Button(g, "play", pr, Lang.S(running ? "EM OPERAÇÃO…" : "JOGAR  ›"), true, !running);
    }
}
