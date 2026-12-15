// MGSTT 2.1 - the uninstaller's screens.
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
    void DrawUninstaller(Graphics g, double t, float ease)
    {
        var r = Panel(g, ease);
        float x = r.X + 28, y = r.Y + 26, w = r.Width - 56;
        string[] names = { Lang.S("CONFIRMAR"), Lang.S("REMOÇÃO"), Lang.S("CONCLUÍDO") };
        for (int i = 0; i < 3; i++)
        {
            float sx = x + i * (w / 3f);
            bool on = unStep >= i;
            Txt(g, (i + 1).ToString("00"), fHead, on ? Scene.Red : Color.FromArgb(90, 150, 160), sx, y);
            Txt(g, names[i], fSmall, on ? Color.White : Color.FromArgb(110, 140, 150), sx + 28, y + 3);
        }
        using (var p = new Pen(Color.FromArgb(50, Scene.Teal), 2f)) g.DrawLine(p, x, y + 26, x + w, y + 26);
        using (var p = new Pen(Scene.Red, 2f)) g.DrawLine(p, x, y + 26, x + w * (unStep + 1) / 3f, y + 26);
        y += 52;
        const double GB = 1024.0 * 1024 * 1024;
        if (unStep == 0)
        {
            Txt(g, Lang.S("DESINSTALAR O JOGO"), fTitle, Color.White, x, y + 6);
            y += 50;
            Txt(g, Lang.S("A pasta do jogo é apagada por inteiro:"), fBody, Color.White, x, y);
            y += 22;
            Field(g, unRoot, x, y, w);
            y += 36;
            if (unInst != null)
                Txt(g, Lang.F("Edição {0}  ·  {1:0.0} GB", unInst.region, unSize / GB), fMono,
                    Color.FromArgb(200, Scene.Ink), x, y);
            y += 26;
            TxtBox(
                g,
                Lang.S(
                    "Saem também os atalhos da Área de Trabalho e a entrada em Aplicativos instalados. As imagens dos seus discos (ISOs) ficam onde estão."),
                fSmall, Color.FromArgb(170, Scene.Ink), x, y, w);
            y += 48;
            if (!string.IsNullOrEmpty(error))
            {
                var box = new RectangleF(x, y, w, Math.Max(44, r.Bottom - 146 - y));
                using (var bb = new SolidBrush(Color.FromArgb(90, 110, 14, 14))) g.FillRectangle(bb, box);
                using (var bp = new Pen(Color.FromArgb(210, 255, 110, 110), 1f))
                    g.DrawRectangle(bp, box.X, box.Y, box.Width, box.Height);
                using (var tb = new SolidBrush(Color.FromArgb(255, 255, 200, 200))) g.DrawString(
                    Lang.S(error), fSmall, tb, new RectangleF(box.X + 10, box.Y + 7, box.Width - 20, box.Height - 10));
            }
            Toggle(g, "keepsaves", Lang.S("Guardar os saves em Documentos"), keepSaves, x, r.Bottom - 128);
            Button(g, "uncancel", new RectangleF(x, r.Bottom - 84, 150, 48), Lang.S("CANCELAR"), false, true);
            Button(g, "uninstall", new RectangleF(r.Right - 28 - 190, r.Bottom - 84, 190, 48), Lang.S("DESINSTALAR"),
                   true, unInst != null, Scene.Red);
        }
        else if (unStep == 1)
        {
            double f = progress?.Fraction ?? 0;
            Txt(g, Lang.S("Apagando os arquivos do jogo…"), fHead, Color.White, x, y + 6);
            y += 44;
            var bar = new RectangleF(x, y, w, 14);
            using (var b = new SolidBrush(Color.FromArgb(40, Scene.Red))) g.FillRectangle(b, bar);
            if (w * f > 1)
                using (var b = new SolidBrush(Scene.Red)) g.FillRectangle(b, new RectangleF(x, y, (float)(w * f), 14));
            y += 28;
            long d = progress == null ? 0 : Interlocked.Read(ref progress.Done);
            Txt(g, Lang.F("{0:0}%   ·   {1} / {2} arquivos", f * 100, d, progress?.Total ?? 0), fMono,
                Color.FromArgb(200, Scene.Ink), x, y);
            y += 40;
            TxtBox(g, Lang.S("Só a pasta do jogo é apagada. Nada fora dela é alterado."), fSmall,
                   Color.FromArgb(150, Scene.Ink), x, y, w);
        }
        else
        {
            bool ok = string.IsNullOrEmpty(error);
            Txt(g, Lang.S(ok ? "JOGO DESINSTALADO" : "DESINSTALAÇÃO INCOMPLETA"), fTitle,
                ok ? Color.FromArgb(94, 225, 126) : Color.FromArgb(255, 150, 150), x, y + 6);
            y += 50;
            if (!ok)
            {
                TxtBox(g, Lang.S(error), fSmall, Color.FromArgb(255, 200, 200), x, y, w);
                y += 52;
            }
            if (unKept != null)
            {
                Txt(g, Lang.S("Seus saves foram guardados em:"), fBody, Color.White, x, y);
                y += 22;
                Field(g, unKept, x, y, w);
                y += 44;
                Button(g, "unsaves", new RectangleF(x, r.Bottom - 84, 190, 48), Lang.S("ABRIR OS SAVES"), false, true);
            }
            else
                Txt(g, Lang.S("Obrigado por jogar."), fBody, Color.FromArgb(170, Scene.Ink), x, y);
            Button(g, "close2", new RectangleF(r.Right - 28 - 150, r.Bottom - 84, 150, 48), Lang.S("FECHAR"), true,
                   true);
        }
    }

    void FinishUninstall()
    {
        var j = unJob;
        unJob = null;
        unStep = 2;
        if (j.IsFaulted)
            error = Core.Friendly(j.Exception.InnerExceptions.First());
        else
        {
            unKept = j.Result;
            message = "Jogo desinstalado.";
            if (Directory.Exists(unRoot))
                error = Lang.S("Alguns arquivos estavam em uso e ficaram na pasta: apague-a à mão.");
        }
    }
}
