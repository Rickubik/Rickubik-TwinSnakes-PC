// MGSTT 2.1 - the launcher's updates: the check in the background and applying one with the game closed.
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
    // updates from the project's GitHub (Updater.cs): checked in the background, applied only with the game closed
    TacticalButton updateBtn;
    UpdateManifest pendingUpdate;
    bool updating = false;
    void StartUpdateCheck()
    {
        if (preview || installation == null) return;
        try
        {
            var old = Path.Combine(Core.Root, "update", "backup");
            if (Directory.Exists(old) && !File.Exists(Path.Combine(Core.Root, "update", "recovery-required")))
                Directory.Delete(old, true);
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }  // (this start proves the last update good)
        RunUpdateCheck(false);
    }
    bool checking = false;
    Stopwatch checkClock = new Stopwatch();
    bool CanCheck()
    {
        return !preview && installation != null && !checking && !updating && !running && pendingUpdate == null &&
               Updater.Enabled;
    }
    void ForceUpdateCheck()
    {
        if (!CanCheck()) return;
        PlaySound();
        RunUpdateCheck(true);
    }
    void RunUpdateCheck(bool force)
    {
        checking = true;
        checkClock.Restart();
        Invalidate();
        Updater.CheckAsync(Core.Root, force)
            .ContinueWith(t =>
                          {
                              try
                              {
                                  if (IsDisposed || !IsHandleCreated) return;
                                  BeginInvoke(new Action(
                                      () =>
                                      {
                                          checking = false;
                                          var r = t.Status == System.Threading.Tasks.TaskStatus.RanToCompletion
                                                      ? t.Result
                                                      : null;
                                          if (r == null)
                                          {
                                              StartContentCheck(force);  // (the program is up to date: is the content?)
                                              RefreshSection();
                                              return;
                                          }
                                          pendingUpdate = r;
                                          message = Lang.F("ATUALIZA\u00c7\u00c3O {0} DISPON\u00cdVEL", r.version);
                                          UiSound.Play(UiSound.Kind.Alert);
                                          RefreshSection();
                                      }));
                              }
                              catch (Exception ignored)
                              {
                                  Err.Ignore(ignored);
                              }
                          });
    }
    void ChooseFirstLanguage(int j)
    {
        if (!askLang) return;
        askLang = false;
        PickLocale(j);
        SaveLanguage(codes[j]);
        UiSound.Play(UiSound.Kind.Choose);
        RefreshSection();
        ShowReportNotice();
    }
    // the one button: the program first (with it comes what the content is to be), then the content
    void ApplyUpdate()
    {
        if (pendingUpdate == null || syncing)
        {
            SyncContent();
            return;
        }
        if (updating || importingVoices || installation == null) return;
        if (running)
        {
            message = Lang.S("FECHE O JOGO ANTES DE ATUALIZAR");
            Invalidate();
            return;
        }
        updating = true;
        RefreshSection();
        var m = pendingUpdate;
        var inst = installation;
        System.Threading.Tasks.Task
            .Run(() => Updater.Apply(Core.Root, inst, m,
                                     (f, txt) =>
                                     {
                                         try
                                         {
                                             BeginInvoke(new Action(() =>
                                                                    {
                                                                        message = Lang.Phase(txt).ToUpperInvariant() +
                                                                                  "  " + (int)(f * 100) + "%";
                                                                        Invalidate();
                                                                    }));
                                         }
                                         catch (Exception ignored)
                                         {
                                             Err.Ignore(ignored);
                                         }
                                     }))
            .ContinueWith(t =>
                          {
                              try
                              {
                                  BeginInvoke(new Action(
                                      () =>
                                      {
                                          updating = false;
                                          string err =
                                              t.IsFaulted ? Core.Friendly(t.Exception.GetBaseException()) : t.Result;
                                          if (err != null)
                                          {
                                              message = Lang.S(err).ToUpperInvariant();
                                              RefreshSection();
                                              return;
                                          }
                                          message = Lang.F("ATUALIZADO PARA {0}: REINICIANDO", m.version);
                                          UiSound.Play(UiSound.Kind.Choose);
                                          Invalidate();
                                          try
                                          {
                                              Process.Start(new ProcessStartInfo(Path.Combine(Core.Root, "MGSTT.exe")) {
                                                  WorkingDirectory = Core.Root, UseShellExecute = true
                                              });
                                          }
                                          catch (Exception ignored)
                                          {
                                              Err.Ignore(ignored);
                                          }
                                          snapDone = true;
                                          Close();
                                      }));
                              }
                              catch (Exception ignored)
                              {
                                  Err.Ignore(ignored);
                              }
                          });
    }
}
