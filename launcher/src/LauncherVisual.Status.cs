// MGSTT 2.1 - the launcher's status line, the language picker's title and the overlays.
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Windows.Forms;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Collections.Generic;
using System.Linq;

partial class LauncherVisual
{
    // the system status, every frame: what the launcher is doing now, with a pulse, a sweep along the top edge and the
    // new state sliding in over the old one (reduced motion: still). A click checks for an update now.
    Rectangle StatusRect()
    { return new Rectangle((int)(ox + 27 * k), (int)(oy + 500 * k), (int)(217 * k), (int)(59 * k)); }
    string statusShown = "", statusPrev = "";
    Color statusColor, statusPrevColor;
    Stopwatch statusClock = Stopwatch.StartNew();
    void DrawStatus(Graphics g)
    {
        string label;
        Color c;
        bool scan = false;
        if (updating)
        {
            label = Lang.S("ATUALIZANDO");
            c = amber;
            scan = true;
        }
        else if (running)
        {
            label = Lang.S("JOGO EM EXECUÇÃO");
            c = teal;
        }
        else if (pendingUpdate != null)
        {
            label = Lang.F("ATUALIZAÇÃO {0}", pendingUpdate.version);
            c = amber;
        }
        else if (pendingContent != null)
        {
            label = Lang.S("CONTEÚDO NOVO");
            c = amber;
        }
        else if (checking && checkClock.ElapsedMilliseconds > 250)
        {
            label = Lang.S("VERIFICANDO ATUALIZAÇÕES");
            c = teal;
            scan = true;
        }
        else if (preview)
        {
            label = Lang.S("MODO PRÉVIA");
            c = amber;
        }
        else if (installation == null)
        {
            label = Lang.S("NÃO INSTALADO");
            c = red;
        }
        else
        {
            label = Lang.S("PRONTO PARA JOGAR");
            c = teal;
        }
        if (label != statusShown)
        {
            statusPrev = statusShown;
            statusPrevColor = statusColor;
            statusShown = label;
            statusColor = c;
            statusClock.Restart();
        }
        bool still = reduceMotion;
        float t = (float)pulseClock.Elapsed.TotalSeconds;
        Panel(g, new Rectangle(27, 500, 217, 59), Color.FromArgb(17, 30, 35));
        Fill(g, new RectangleF(27, 500, 217, 2), Color.FromArgb(63, 101, 102));
        var clip = g.Clip;
        g.SetClip(new Rectangle(28, 500, 216, 59));
        if (!still)
        {
            float sx = 27 - 70 + ((t * .42f) % 1f) * (217 + 140);
            using (var b = new LinearGradientBrush(new RectangleF(sx, 500, 70, 2), Color.FromArgb(0, c),
                                                   Color.FromArgb(230, c), 0f) { WrapMode = WrapMode.TileFlipX })
                g.FillRectangle(b, sx, 500, 70, 2);
        }
        T(g, Lang.S("STATUS DO SISTEMA"), 39, 508, 10, muted, FontStyle.Regular, "Consolas");
        float cx = 43.5f, cy = 535.5f;
        if (!still)
        {
            float p = (t % 1.6f) / 1.6f, r = 3.5f + 6.5f * p;
            using (var pn = new Pen(Color.FromArgb((int)(170 * (1 - p) * (1 - p)), c), 1.4f))
                g.DrawEllipse(pn, cx - r, cy - r, 2 * r, 2 * r);
        }
        float glow = still ? 1 : .72f + .28f * (float)Math.Sin(t * 3.1);
        using (var br = new SolidBrush(Color.FromArgb((int)(255 * glow), c)))
            g.FillEllipse(br, cx - 3.5f, cy - 3.5f, 7, 7);
        float e = still ? 1 : Math.Min(1, statusClock.ElapsedMilliseconds / 340f),
              ease = 1 - (1 - e) * (1 - e) * (1 - e);
        if (ease < 1 && statusPrev.Length > 0) StatusLabel(g, statusPrev, 527 - 9 * ease, (int)(255 * (1 - ease)));
        StatusLabel(g, label, 527 + 9 * (1 - ease), (int)(255 * ease));
        if (scan && !still)
        {
            // the scan: a light block running along a thin track
            Fill(g, new RectangleF(54, 550, 178, 2), Color.FromArgb(40, c));
            float q = (t * .9f) % 1f, bx = 54 + q * (178 + 40) - 40;
            using (var b = new LinearGradientBrush(new RectangleF(bx, 549, 40, 4), Color.FromArgb(0, c),
                                                   Color.FromArgb(240, c), 0f) { WrapMode = WrapMode.TileFlipX })
                g.FillRectangle(b, Math.Max(54, bx), 549, Math.Max(0, Math.Min(232, bx + 40) - Math.Max(54, bx)), 4);
        }
        else
        {
            string sub = "v" + ver + (installation != null ? "  ·  " + installation.region : "");
            if (CanCheck()) sub += "  ·  " + Lang.S("VERIFICAR") + " ›";
            T(g, sub, 54, 546, 9, muted, FontStyle.Regular, "Consolas");
        }
        g.Clip = clip;
    }
    void StatusLabel(Graphics g, string s, float y, int alpha)
    {
        if (alpha <= 0) return;
        float size = 14;
        using (var f = new Font("Segoe UI", size, FontStyle.Bold, GraphicsUnit.Pixel))
        {
            float w = g.MeasureString(s, f, PointF.Empty, StringFormat.GenericTypographic).Width;
            if (w > 182) size = Math.Max(9, size * 182 / w);
        }
        T(g, s, 54, y + (14 - size) * .6f, size, Color.FromArgb(Math.Min(255, alpha), white), FontStyle.Bold);
    }
    // the picker's title: the same question in each language, one after the other
    void DrawLangTitle(Graphics g)
    {
        float t = (float)pulseClock.Elapsed.TotalSeconds;
        if (reduceMotion)
        {
            T(g, Lang.PickTitle[0] + "  /  " + Lang.PickTitle[1], 338, 168, 22, white, FontStyle.Bold, "Bahnschrift");
            return;
        }
        int i = (int)(t / 1.9f) % Lang.PickTitle.Length;
        float ph = t / 1.9f - (float)Math.Floor(t / 1.9f);
        float a = Math.Min(1, Math.Min(ph * 5, (1 - ph) * 5));
        T(g, Lang.PickTitle[i], 338, 168 + 6 * (1 - a), 27, Color.FromArgb((int)(255 * a), white), FontStyle.Bold,
          "Bahnschrift");
        Fill(g, new RectangleF(338, 204, 140 * a, 2), Color.FromArgb((int)(200 * a), teal));
    }
    void DrawOverlay(Graphics g, int fade)
    {
        Fill(g, new RectangleF(0, 0, W, 54), Color.FromArgb(8, 13, 16));
        Line(g, 0, 54, W, 54, Color.FromArgb(62, 88, 88));
        var mark = g.Save();
        g.TranslateTransform(24, 5);
        g.ScaleTransform(1.3f, 1.3f);
        GameCube.Draw(g, 0, 0);
        g.Restore(mark);
        T(g, "RICKUBIK", 77, 11, 24, white, FontStyle.Bold);
        T(g, "MGSTT 2.1 / PC EDITION", 79, 37, 9, teal, FontStyle.Regular, "Consolas");
        using (var b = new LinearGradientBrush(new Rectangle(0, 55, 267, 570), Color.FromArgb(185, 17, 32, 38),
                                               Color.FromArgb(220, 10, 18, 23), 90))
            g.FillRectangle(b, 0, 55, 267, 570);
        Line(g, 266, 55, 266, 625, Color.FromArgb(60, 83, 86));
        Fill(g, new RectangleF(27, 83, 3, 9), Color.FromArgb(88, 214, 196));
        T(g, "S H A D O W   M O S E S", 38, 80, 11, muted, FontStyle.Regular, "Consolas");
        T(g, Lang.S(preferences ? "AJUSTES" : "CENTRAL"), 26, 102, 31, white, FontStyle.Bold, "Bahnschrift");
        T(g, Lang.S(preferences ? "DO LAUNCHER" : "DE OPERA\u00c7\u00d5ES"), 28, 139, 17, teal);
        Line(g, 28, 166, 243, 166, Color.FromArgb(51, 76, 80));
        if (!preferences) Line(g, 29, 373, 244, 373, Color.FromArgb(43, 66, 70));
        // Independent animated indicator, outside the buttons, follows selected row.
        for (int i = 0; i < 4; i++)
            Fill(g, new RectangleF(20 + i, navY + 5, 1, 33), Color.FromArgb(22 + i * 20, 55, 213, 197));
        Fill(g, new RectangleF(24, navY + 5, 3, 33), Color.FromArgb(145, 235, 220));
        // (the system status is drawn every frame, animated: DrawStatus)
        Line(g, 28, 575, 243, 575, Color.FromArgb(44, 67, 70));
        T(g, "MGSTT 2.1", 29, 585, 12, white, FontStyle.Bold);
        T(g, "FAN PROJECT / BETA " + ver, 29, 603, 9, muted, FontStyle.Regular, "Consolas");
        // Real existing cover artwork, private visual review. No fabricated art.
        Panel(g, new Rectangle(716, 78, 378, 526), Color.FromArgb(95, 14, 23, 28));
        DrawCase(g);
        Fill(g, new RectangleF(716, 578, 378, 26), Color.FromArgb(135, 8, 13, 17));
        T(g, manual ? "MANUAL" : "THE TWIN SNAKES", 731, 583, 12, white, FontStyle.Bold);
        T(g, manual ? (art == 0 ? (page + 1) + "/40" : (page + 1) + "/2") : artifactNames[art], 987, 584, 10, teal,
          FontStyle.Regular, "Consolas");
        T(g,
          section == 0   ? "TACTICAL ESPIONAGE ACTION"
          : section == 1 ? "SYSTEM / RENDER"
          : section == 2 ? "LOCAL / STORAGE"
          : section == 3 ? "LANGUAGE / EDITION"
          : section == 5 ? "SYSTEM / AUDIO"
          : section == 6 ? "SYSTEM / MOTION"
          : section == 7 ? "LOCAL / MEMORY CARD"
                         : "PROJECT / INFORMATION",
          292, 91, 12, teal, FontStyle.Regular, "Consolas");
        DrawSection(g);
        Fill(g, new RectangleF(0, 625, W, 55), Color.FromArgb(8, 13, 16));
        Line(g, 0, 625, W, 625, Color.FromArgb(51, 75, 77));
        Fill(g, new RectangleF(28, 650, 6, 6), preview ? red : teal);
        string msg = Lang.S(message) ?? "";
        // (a long one, as what went wrong and what to do about it, in two lines)
        if (msg.Length > 110)
            TW(g, msg, 46, 633, 910, 36, 11.5f, muted);
        else
            T(g, msg, 46, 642, 13, muted, room: 910);
        T(g, "LOCAL / v" + ver, 975, 643, 12, teal, FontStyle.Regular, "Consolas");
        if (askLang) DrawFirstLanguage(g);
        if (fade > 0) Fill(g, new RectangleF(268, 55, 440, 570), Color.FromArgb(fade, 10, 15, 19));
    }

    // the words of the section that is open (its controls draw themselves)
    void DrawSection(Graphics g)
    {
        if (section == 0)
        {
            T(g, "METAL GEAR", 290, 124, 47, white, FontStyle.Bold, "Bahnschrift");
            T(g, "SOLID", 290, 178, 47, white, FontStyle.Bold, "Bahnschrift");
            T(g, "THE TWIN SNAKES", 293, 242, 24, teal, FontStyle.Bold, "Bahnschrift");
            Fill(g, new RectangleF(293, 284, 48, 3), red);
            Line(g, 341, 285, 646, 285, Color.FromArgb(54, 75, 76));
            T(g, Lang.S("EDI\u00c7\u00c3O"), 292, 309, 12, muted, FontStyle.Regular, "Consolas");
            T(g, installation == null ? "PAL / USA / JAP / KO" : installation.region, 292, 332, 23, white,
              FontStyle.Bold);
            T(g,
              Lang.S(installation == null ? "Nenhuma instala\u00e7\u00e3o validada nesta pr\u00e9via."
                                          : "Discos e perfil vinculados \u00e0 instala\u00e7\u00e3o local."),
              292, 369, 13, muted);
            T(g, Lang.S("RENDERIZADOR"), 292, 414, 12, teal, FontStyle.Regular, "Consolas");
            if (contentNote != null)
            {
                T(g, Lang.S("CONTEÚDO DO JOGO"), 292, 513, 15, amber, FontStyle.Bold);
                TW(g, contentNote(), 292, 534, 362, 54, 12, white);
            }
            else
            {
                T(g, Lang.S(preview ? "INICIALIZA\u00c7\u00c3O BLOQUEADA" : "PRONTO PARA INICIAR"), 292, 533, 15, teal,
                  FontStyle.Bold);
                T(g,
                  Lang.S(preview ? "Dispon\u00edvel ap\u00f3s valida\u00e7\u00e3o da instala\u00e7\u00e3o."
                                 : "Use o bot\u00e3o Play ao lado da capa."),
                  292, 559, 13, muted);
            }
        }
        else if (section == 1)
        {
            T(g, Lang.S("GR\u00c1FICOS"), 292, 120, 30, white, FontStyle.Bold, room: 174);  // (DX12 is beside it)
            for (int i = 0; i < 10; i++)
                T(g, Lang.S(gfxLabels[i]), 292 + (i % 2) * 181, 162 + (i / 2) * 77, 10, teal, FontStyle.Regular,
                  "Consolas");
            T(g, Lang.S("Aplicados ao iniciar. O preset vale para o jogo inteiro, como no menu."), 292, 568, 12, white);
            T(g, Lang.S("MSAA 2x: o dobro de pixels, sem MSAA. 8x: 4x MSAA + o dobro de pixels (beta)."), 292, 588, 11,
              muted);
        }
        else if (section == 2)
        {
            T(g, Lang.S("ARQUIVOS"), 292, 136, 33, white, FontStyle.Bold);
            T(g, Lang.S("01   Discos da edi\u00e7\u00e3o"), 292, 188, 15, white);
            T(g, Lang.S("02   Perfil e saves isolados"), 292, 213, 15, white);
            T(g, Lang.S("03   Recursos locais"), 292, 238, 15, white);
            T(g,
              Lang.S(installation == null ? "Dispon\u00edvel ap\u00f3s instala\u00e7\u00e3o validada."
                                          : "Pasta independente da instala\u00e7\u00e3o."),
              292, 268, 13, muted);
            TW(g, VoicesText(), 292, 554, 410, 66, 11, amber);
        }
        else if (section == 3)
        {
            T(g, translatedNav[locale][3], 292, 136, 30, white, FontStyle.Bold);
            T(g, Lang.S("CAPA / MANUAL"), 292, 430, 12, teal, FontStyle.Regular, "Consolas");
            T(g, artifactNames[art] + (editions[locale] < 0 ? "  /  FALLBACK" : ""), 292, 455, 18, white);
            T(g, Lang.S("O idioma vale para o launcher e para o jogo. A regi\u00e3o vem dos seus discos."), 292, 492,
              13, muted);
        }
        else if (section == 7)
        {
            T(g, translatedNav[locale][5], 292, 114, 30, white, FontStyle.Bold);
            TW(g, Lang.S("Saves do GameCube de qualquer região: o launcher converte na hora para a sua edição."), 292,
               152, 410, 38, 12, muted);
            if (found.Count == 0)
            {
                TW(g, "1   " + Lang.S("PROCURAR NO DOLPHIN acha sozinho os cartões de memória do Dolphin."), 292, 256,
                   410, 40, 13, white);
                TW(g,
                   "2   " +
                       Lang.S(
                           "ESCOLHER ARQUIVO, ou arraste para esta janela: cartão .raw ou saves .gci .gcs .sav (Dolphin, Nintendont)."),
                   292, 306, 410, 58, 13, white);
                TW(g,
                   "3   " + Lang.S("A conversão é na hora; o cartão anterior fica guardado em Profile\\saves\\backup."),
                   292, 374, 410, 40, 13, white);
            }
            T(g, savesCardInfo, 292, 493, 11, teal, FontStyle.Regular, "Consolas");
            TW(g, savesNote(), 292, 576, 410, 40, 11, amber);
        }
        else if (section == 5)
        {
            T(g, Lang.S("SOM DO LAUNCHER"), 292, 136, 30, white, FontStyle.Bold);
            T(g, Lang.S("Ativa os sons locais de navega\u00e7\u00e3o e sele\u00e7\u00e3o."), 292, 201, 14, muted);
            T(g, Lang.S("O volume do jogo permanece independente."), 292, 230, 14, muted);
        }
        else if (section == 6)
        {
            T(g, Lang.S("ANIMA\u00c7\u00d5ES"), 292, 136, 30, white, FontStyle.Bold);
            T(g, Lang.S("Controle das transi\u00e7\u00f5es e efeitos da interface."), 292, 201, 14, muted);
            T(g, Lang.S("Reduza o movimento para uma interface est\u00e1tica."), 292, 230, 14, muted);
        }
        else
        {
            T(g, "MGSTT 2.1", 292, 136, 35, white, FontStyle.Bold);
            T(g, Lang.S("Projeto de f\u00e3s, n\u00e3o oficial."), 292, 202, 16, muted);
            T(g, "Metal Gear e The Twin Snakes", 292, 240, 16, white);
            T(g, Lang.S("Marcas e artes de seus respectivos titulares."), 292, 270, 13, muted);
            T(g, Lang.S("Atribui\u00e7\u00f5es e licen\u00e7as acompanham o pacote."), 292, 324, 14, teal);
        }
    }

    // the first-start language picker (its title, animated, is drawn every frame: DrawLangTitle)
    void DrawFirstLanguage(Graphics g)
    {
        Fill(g, new RectangleF(0, 55, W, 570), Color.FromArgb(214, 6, 11, 14));
        Panel(g, new Rectangle(318, 146, 484, 392), Color.FromArgb(246, 12, 21, 25));
        Fill(g, new RectangleF(318, 146, 484, 2), Color.FromArgb(63, 101, 102));
        Fill(g, new RectangleF(336, 146, 72, 3), red);
        T(g, "LANGUAGE  \u00b7  IDIOMA  \u00b7  LANGUE  \u00b7  SPRACHE  \u00b7  \u8a00\u8a9e  \u00b7  \uc5b8\uc5b4",
          338, 214, 10, teal, FontStyle.Regular, "Consolas");
        T(g, "Vale para o launcher e para o jogo. D\u00e1 para trocar depois em Configura\u00e7\u00f5es.", 338, 486, 11,
          muted);
        T(g, "Applies to the launcher and the game. You can change it later in Settings.", 338, 504, 11, muted);
    }
}
