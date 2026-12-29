// The launcher's window as it is built: its buttons and pages, in the order the constructor asks for them.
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
    // the window: its size, where it opens, its icon
    void BuildWindow()
    {
        Text = "MGSTT 2.1 | Launcher";
        FormBorderStyle = FormBorderStyle.None;
        MaximizeBox = true;
        MinimizeBox = true;
        MinimumSize = new Size(760, 460);
        StartPosition = FormStartPosition.CenterScreen;
        AutoScaleMode = AutoScaleMode.None;
        DoubleBuffered = true;
        BackColor = bg;
        Rectangle wa = System.Windows.Forms.Screen.FromPoint(Cursor.Position).WorkingArea;
        k = Math.Min(1.15f, Math.Min((wa.Width - 40f) / W, (wa.Height - 40f) / H));
        k = Math.Max(.55f, k);
        ClientSize = new Size((int)(W * k), (int)(H * k));
        StartPosition = FormStartPosition.Manual;
        Location = new Point(wa.Left + (wa.Width - Width) / 2, wa.Top + (wa.Height - Height) / 2);
        try
        {
            Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
    }

    // what is installed here, and whether Windows lists it
    void OpenInstallation()
    {
        // Audio loaded on first interaction.
        message =
            preview ? "PR\u00c9VIA VISUAL  /  INICIALIZA\u00c7\u00c3O DESABILITADA" : "INSTALA\u00c7\u00c3O LOCAL";
        if (!preview) try
            {
                installation = Core.VerifyLayout(Core.Root);
            }
            catch (Exception ex)
            {
                message = Core.Friendly(ex);
            }
        if (installation != null) try
            {
                profDir = Core.Safe(Core.Root, installation.profile);
                ver = Updater.InstalledVersion(Core.Root);
            }
            catch (Exception ignored)
            {
                Err.Ignore(ignored);
            }
        // (2.1.4) Windows' Installed apps lists the game (installs made before had no entry); tests off screen leave it alone
        if (installation != null && Environment.GetEnvironmentVariable("MGSTT_OFFSCREEN") != "1" &&
            !Uninstaller.Registered(Core.Root))
            Uninstaller.Register(Core.Root, installation);
    }

    void BuildSidebar()
    {
        for (int i = 0; i < 6; i++)
        {
            int j = i;
            nav[i] = Btn(names[i], 29, navPositions[i], 215, 43,
                         () =>
                         {
                             if (j == 1)
                                 SwitchSidebar(true);
                             else
                                 ChangeSection(j == 5 ? 7 : j);
                         });
            nav[i].NavIndex = i == 5 ? 9 : i;
        }
    }

    void BuildSaves()
    {
        // SAVES: GameCube saves from any region, converted on import to the installed edition
        scanSaves = Btn("PROCURAR NO DOLPHIN", 292, 192, 200, 42, ScanDolphin);
        Small(scanSaves, 7.6f);
        pickSaves = Btn("ESCOLHER ARQUIVO", 500, 192, 200, 42, PickSaveFiles);
        Small(pickSaves, 7.6f);
        for (int i = 0; i < 6; i++)
        {
            int j = i;
            saveRows[i] = Btn("", 292, 244 + i * 40, 408, 36, () => ToggleSave(j));
            Small(saveRows[i], 8f);
        }
        savesPrev = Btn("<", 618, 486, 38, 28,
                        () =>
                        {
                            if (savesPage > 0)
                            {
                                savesPage--;
                                PlaySound();
                                RefreshSection();
                            }
                        });
        savesNext = Btn(">", 662, 486, 38, 28,
                        () =>
                        {
                            if ((savesPage + 1) * 6 < found.Count)
                            {
                                savesPage++;
                                PlaySound();
                                RefreshSection();
                            }
                        });
        importSaves = Btn("IMPORTAR", 292, 524, 408, 46, ImportSelected);
        importSaves.Primary = true;
        AllowDrop = true;
        DragEnter += (s, e) =>
        {
            if (!askLang && !preview && installation != null && e.Data.GetDataPresent(DataFormats.FileDrop))
                e.Effect = DragDropEffects.Copy;
        };
        DragDrop += (s, e) =>
        {
            if (!(e.Data.GetData(DataFormats.FileDrop) is string[] f)) return;
            var disc = f.OrderByDescending(x => x.EndsWith(".cue", StringComparison.OrdinalIgnoreCase))
                           .FirstOrDefault(IsPlayStationImage);
            if (disc != null) ImportVoices(disc);
            else if (f.Any(IsFanDub)) InstallFanDub(f.First(IsFanDub));
            else LoadSaves(f, true);
        };
    }

    void BuildPreferences()
    {
        exitNav = Btn("SAIR", 29, 450, 215, 40,
                      () =>
                      {
                          Close();
                      });
        exitNav.NavIndex = 5;
        backNav = Btn("VOLTAR", 29, 450, 215, 40, () => SwitchSidebar(false));
        backNav.NavIndex = 6;
        renderNav = Btn("GR\u00c1FICOS", 29, 241, 215, 43, () => ChangeSection(1));
        renderNav.NavIndex = 1;
        audioNav = Btn("SOM", 29, 289, 215, 43, () => ChangeSection(5));
        audioNav.NavIndex = 7;
        motionNav = Btn("ANIMA\u00c7\u00d5ES", 29, 337, 215, 43, () => ChangeSection(6));
        motionNav.NavIndex = 8;
        soundPref = Btn("SOM ATIVADO", 292, 305, 354, 48, ToggleSound);
        motionPref = Btn("ANIMA\u00c7\u00d5ES SUAVES", 292, 305, 354, 48, ToggleMotion);
        KeyPreview = true;
        KeyDown += (s, e) =>
        {
            if (e.KeyCode == Keys.Escape && preferences)
            {
                SwitchSidebar(false);
                e.Handled = true;
            }
        };
    }

    void BuildActions()
    {
        dx = Btn("DIRECTX 12", 292, 438, 173, 48,
                 () =>
                 {
                     backend = 0;
                     RefreshSection();
                 });
        vk = Btn("VULKAN", 473, 438, 173, 48,
                 () =>
                 {
                     backend = 1;
                     RefreshSection();
                 });
        play = Btn("JOGAR", 1010, 509, 72, 72, StartGame);
        play.RoundPlay = true;
        play.ShapeCircle();
        hints.SetToolTip(play, "Jogar");
        open = Btn("ABRIR PASTA", 292, 503, 354, 38,
                   () =>
                   {
                       if (installation != null) Process.Start("explorer.exe", Core.Root);
                   });
        // a desktop shortcut that starts the game without this window (MGSTT.exe --play), and the uninstaller
        directBtn = Btn("ATALHO: JOGAR DIRETO", 292, 417, 354, 38,
                        () =>
                        {
                            if (installation == null) return;
                            try
                            {
                                Core.DirectShortcut(Core.Root);
                                message = "ATALHO CRIADO NA \u00c1REA DE TRABALHO";
                                UiSound.Play(UiSound.Kind.Choose);
                            }
                            catch (Exception ex)
                            {
                                message = Core.Friendly(ex);
                            }
                            Invalidate();
                        });
        reportBtn = Btn("RELATAR PROBLEMA", 292, 374, 354, 38, () => AskReport(ReportWizard.From.Launcher));
        fanDubBtn = Btn("INSTALAR FANDUB", 292, 331, 354, 38, FanDubMenu);
        voicesBtn = Btn("FALAS DO OTACON EM ESPANHOL", 292, 288, 354, 38, PickSpanishDisc);
        Small(voicesBtn, 8f);
        uninstallBtn = Btn("DESINSTALAR", 292, 460, 354, 38,
                           () =>
                           {
                               if (installation == null || running) return;
                               try
                               {
                                   Uninstaller.StartFromTemp(Core.Root);
                                   snapDone = true;
                                   Close();
                               }
                               catch (Exception ex)
                               {
                                   message = Core.Friendly(ex);
                                   Invalidate();
                               }
                           });
    }

    // the update button, the window's own buttons, the languages
    void BuildFrame()
    {
        updateBtn = Btn("ATUALIZAR", 292, 590, 354, 38, ApplyUpdate);
        updateBtn.Visible = false;
        updateBtn.Primary = true;
        close = Btn("X", 1065, 15, 35, 30,
                    () =>
                    {
                        Close();
                    });
        maxButton = Btn("\u25a1", 1022, 15, 35, 30, ToggleMax);
        min = Btn("-", 979, 15, 35, 30,
                  () =>
                  { WindowState = FormWindowState.Minimized; });
        for (int i = 0; i < 8; i++)
        {
            int j = i;
            languages[i] = Btn(languageNames[i], 292 + (i % 2) * 181, 205 + (i / 2) * 51, 173, 43,
                               () =>
                               {
                                   PickLocale(j);
                                   SaveLanguage(codes[j]);
                               });
        }
        for (int i = 0; i < 8; i++)
        {
            int j = i;
            firstLang[i] =
                Btn(Lang.Names[i], 338 + (i % 2) * 226, 242 + (i / 2) * 58, 218, 48, () => ChooseFirstLanguage(j));
            firstLang[i].Visible = false;
        }
    }

    // the case and its manual, the graphics' buttons
    void BuildManual()
    {
        manualButton = Btn("MANUAL", 737, 534, 170, 35,
                           () =>
                           {
                               manual = !manual;
                               page = 0;
                               UpdatePage();
                               PlaySound();
                           });
        manualButton.BookStyle = true;
        previous = Btn("<", 908, 527, 48, 40,
                       () =>
                       {
                           if (page > 0) page--;
                           UpdatePage();
                           PlaySound();
                       });
        next = Btn(">", 968, 527, 48, 40,
                   () =>
                   {
                       if (page < (art == 0 ? 39 : 1)) page++;
                       UpdatePage();
                       PlaySound();
                   });
        soundButton = Btn("Som", 936, 14, 35, 30, ToggleSound);
        soundButton.AudioIcon = true;
        hints.SetToolTip(soundButton, "Ativar ou silenciar som do launcher");
        for (int i = 0; i < 10; i++)
        {
            int j = i;
            gfx[i] = Btn("", 292 + (i % 2) * 181, 180 + (i / 2) * 77, 173, 43, () => CycleGfx(j));
            hints.SetToolTip(gfx[i], "Clique para alternar a op\u00e7\u00e3o");
        }
    }

    void ReadChoices()
    {
        // Media is deferred until the native window has appeared.
        LoadGraphics();
        {
            // the language the game's own menu chose (GAME > Language writes settings.ini only) wins over the
            // launcher's saved one: PLAY writes the launcher's to settings.ini, and a Spanish chosen in the game went
            // back to the launcher's language at the next start
            string saved = Lang.Saved(profDir);
            string pick = Lang.Pick(gameLanguage, saved);
            if (pick != null)
            {
                locale = Math.Max(0, Array.IndexOf(codes, pick));
                if (pick != saved) Lang.SetIni(profDir, "ui_language", pick);
            }
            else
                askLang = true;
        }
        Lang.Code = codes[locale];  // the texts drawn with Lang.S (SAVES, notes, errors) follow the chosen language too
        try
        {
            foreach (var l in File.ReadAllLines(Path.Combine(profDir, "launcher.ini")))
            {
                if (l == "ui_sound=0") sound = false;
                if (l == "ui_motion=0") reduceMotion = true;
            }
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
        soundButton.Muted = !sound;
        UiSound.Muted = !sound;
        TacticalButton.HoverSound = () => UiSound.Play(UiSound.Kind.Hover);
    }

    // the pictures and what is looked for, once the window is there
    void WhenShown()
    {
        Shown += (s, e) => BeginInvoke(
            new Action(() =>
                       {
                           if (IsDisposed) return;
                           artReady = true;
                           cover = LoadArt(art + "-front");
                           snakeFrames = new[] { LoadArt("snake-0"), LoadArt("snake-1"), LoadArt("snake-2") };
                           StartUpdateCheck();
                           AskReportAfterCrash();
                           ShowReportNotice();
                           {
                               reel = SnakeReel.FromResources("snake-motion-", 24, Color.FromArgb(108, 7, 16, 19));
                               if (reel != null)
                               {
                                   reel.Resize(ReelRect().Size);
                                   reel.Still = reduceMotion;
                                   reel.Start();
                               }
                           }
                           Invalidate();
                       }));
    }

    // a frame of the launcher: the sidebar, the case, the scene behind
    void Animate()
    {
        if (WindowState == FormWindowState.Minimized || !Visible) return;
        ContentTick();
        foreach (var item in nav)
            if (item != null && item.Visible) item.AnimateNav();
        foreach (var item in new[] { exitNav, backNav, renderNav, audioNav, motionNav })
            if (item.Visible) item.AnimateNav();
        float row = SelectedRow(), ny = row - navY;
        bool redraw = false;
        if (Math.Abs(ny) > .15f)
        {
            navY += reduceMotion ? ny : ny * .24f;
            redraw = true;
        }
        else if (navY != row)
        {
            navY = row;
            redraw = true;
        }
        if (sidebarPhase != 0)
        {
            float progress =
                reduceMotion
                    ? 1
                    : Math.Min(1, sidebarTransition.ElapsedMilliseconds / (sidebarPhase == 1 ? 155f : 270f));
            bool outgoing = sidebarPhase == 1;
            float reveal = outgoing ? 1 - progress : 1 - (1 - progress) * (1 - progress);
            sidebarOffset = (outgoing ? -12 : 12) * (1 - reveal);
            foreach (var item in SideItems())
                if (item.Visible)
                {
                    item.Left = (int)(ox + (29 + sidebarOffset) * k);
                    item.Reveal = reveal;
                    item.Invalidate();
                }
            if (progress >= 1)
            {
                if (outgoing)
                    ApplySidebar(sidebarTarget);
                else
                {
                    sidebarPhase = 0;
                    sidebarOffset = 0;
                }
            }
            redraw = true;
        }
        if (play.Visible && WindowState != FormWindowState.Minimized && !reduceMotion &&
            pulseClock.ElapsedMilliseconds - lastPulse >= 32)
        {
            lastPulse = pulseClock.ElapsedMilliseconds;
            play.Pulse = (float)(pulseClock.Elapsed.TotalSeconds * 1.9);
            play.Invalidate();
        }

        float d = targetAngle - angle;
        if (Math.Abs(d) > .15f)
        {
            angle += reduceMotion ? d : d * .20f;
            redraw = true;
        }
        if (reel != null)
        {
            reel.Paused = WindowState == FormWindowState.Minimized;
            reel.Slow = Form.ActiveForm != this;
            reel.Still = reduceMotion;
            int v = reel.Version;
            if (v != reelSeen)
            {
                reelSeen = v;
                sceneTime = (float)(pulseClock.Elapsed.TotalSeconds * .65);
                redraw = true;
            }
        }
        else if (!reduceMotion && WindowState != FormWindowState.Minimized &&
                 pulseClock.ElapsedMilliseconds - lastScene >= 83)
        {
            lastScene = pulseClock.ElapsedMilliseconds;
            sceneTime = (float)(pulseClock.Elapsed.TotalSeconds * .65);
            redraw = true;
        }
        if (redraw || (!reduceMotion && transition.ElapsedMilliseconds < 330)) Invalidate();
    }

    // the case turned by hand, the status line pressed
    void FollowMouse()
    {
        MouseDown += (s, e) =>
        {
            if (e.Button == MouseButtons.Left && !askLang && StatusRect().Contains(e.Location))
            {
                ForceUpdateCheck();
                return;
            }
            if (e.Button == MouseButtons.Left && !askLang && !manual && e.X - ox > 716 * k && e.X - ox < 1094 * k &&
                e.Y - oy > 78 * k && e.Y - oy < 510 * k)
            {
                turning = true;
                lastX = e.X;
                Capture = true;
            }
        };
        MouseMove += (s, e) =>
        {
            if (Capture && turning && e.Button == MouseButtons.Left)
            {
                targetAngle += (e.X - lastX) / k * .75f;
                lastX = e.X;
                Invalidate();
            }
        };
        MouseUp += (s, e) =>
        {
            turning = false;
            Capture = false;
        };
        MouseMove += (s, e) =>
        {
            if (!Capture)
                Cursor = !askLang && CanCheck() && StatusRect().Contains(e.Location) ? Cursors.Hand : Cursors.Default;
        };
    }
}
