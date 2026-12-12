// MGSTT 2.1 - the launcher's and installer's own language, asked on the first start.
// One choice for the launcher and the game (settings.ini language=). Kept in Profile\launcher.ini as ui_language=.
// Keys are the Portuguese texts as written in the code; a missing translation shows the Portuguese one.
// MGSTT_UI_LANG=<code>: force a language (tests); MGSTT_ASK_LANG=1: ask again even when one is saved.
using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

static class Lang
{
    public static readonly string[] Codes = { "pt-br", "en", "fr", "de", "es", "it", "ja", "ko" };
    public static readonly string[] Names = { "PORTUGUÊS (BR)", "ENGLISH", "FRANÇAIS", "DEUTSCH", "ESPAÑOL", "ITALIANO", "日本語", "한국어" };
    // the picker's title, in every language (the player may read none of the others)
    public static readonly string[] PickTitle = { "ESCOLHA O IDIOMA", "CHOOSE YOUR LANGUAGE", "CHOISISSEZ LA LANGUE", "SPRACHE WÄHLEN",
                                                  "ELIGE EL IDIOMA", "SCEGLI LA LINGUA", "言語を選択", "언어 선택" };
    public static string Code = "pt-br";
    public static int Index => Math.Max(0, Array.IndexOf(Codes, Code));

    public static string S(string pt)
    {
        if (pt == null || Code == "pt-br") return pt;
        int i = Array.IndexOf(Codes, Code) - 1;
        return i >= 0 && T.TryGetValue(pt, out var t) && i < t.Length && !string.IsNullOrEmpty(t[i]) ? t[i] : pt;
    }
    public static string F(string pt, params object[] a) => string.Format(S(pt), a);

    // the installer's progress phases: fixed texts and "prefix + name"
    static readonly string[] PhasePrefixes = { "Baixando o pacote ", "Lendo o pacote ", "Descompactando ", "Instalando a edição ", "Baixando ", "Instalando ", "Atualizado para " };
    public static string Phase(string p)
    {
        if (string.IsNullOrEmpty(p) || Code == "pt-br") return p;
        foreach (var pre in PhasePrefixes) if (p.StartsWith(pre, StringComparison.Ordinal)) return S(pre) + p.Substring(pre.Length);
        return S(p);
    }

    // the saved choice (Profile\launcher.ini ui_language=), or null when never chosen
    public static string Saved(string profileDir)
    {
        string forced = Environment.GetEnvironmentVariable("MGSTT_UI_LANG");
        if (Array.IndexOf(Codes, forced) >= 0) return forced;
        if (Environment.GetEnvironmentVariable("MGSTT_ASK_LANG") == "1" || profileDir == null) return null;
        try
        {
            foreach (var l in File.ReadAllLines(Path.Combine(profileDir, "launcher.ini")))
                if (l.StartsWith("ui_language=", StringComparison.Ordinal))
                {
                    string c = l.Substring(12).Trim();
                    if (Array.IndexOf(Codes, c) >= 0) return c;
                }
        }
        catch { }
        return null;
    }
    // launcher.ini keeps its other keys (launcher_window=...)
    public static void SetIni(string profileDir, string key, string value)
    {
        if (profileDir == null) return;
        try
        {
            string p = Path.Combine(profileDir, "launcher.ini");
            var lines = new List<string>();
            if (File.Exists(p)) foreach (var l in File.ReadAllLines(p)) if (l.Length > 0 && !l.StartsWith(key + "=", StringComparison.Ordinal)) lines.Add(l);
            lines.Add(key + "=" + value);
            Directory.CreateDirectory(profileDir);
            File.WriteAllText(p, string.Join("\r\n", lines) + "\r\n", new UTF8Encoding(false));
        }
        catch { }
    }

    //                                       en, fr, de, es, it, ja, ko
    static readonly Dictionary<string, string[]> T = new Dictionary<string, string[]>(StringComparer.Ordinal)
    {
        // ---- launcher
        ["SAIR"] = new[] { "EXIT", "QUITTER", "BEENDEN", "SALIR", "ESCI", "終了", "종료" },
        ["VOLTAR"] = new[] { "BACK", "RETOUR", "ZURÜCK", "VOLVER", "INDIETRO", "戻る", "뒤로" },
        ["GRÁFICOS"] = new[] { "GRAPHICS", "GRAPHISMES", "GRAFIK", "GRÁFICOS", "GRAFICA", "グラフィック", "그래픽" },
        ["SOM"] = new[] { "SOUND", "SON", "TON", "SONIDO", "AUDIO", "サウンド", "사운드" },
        ["ANIMAÇÕES"] = new[] { "ANIMATIONS", "ANIMATIONS", "ANIMATIONEN", "ANIMACIONES", "ANIMAZIONI", "アニメーション", "애니메이션" },
        ["SOM ATIVADO"] = new[] { "SOUND ON", "SON ACTIVÉ", "TON AN", "SONIDO ACTIVADO", "AUDIO ATTIVO", "サウンド オン", "사운드 켜짐" },
        ["SOM DESATIVADO"] = new[] { "SOUND OFF", "SON DÉSACTIVÉ", "TON AUS", "SONIDO DESACTIVADO", "AUDIO DISATTIVATO", "サウンド オフ", "사운드 꺼짐" },
        ["MOVIMENTO REDUZIDO"] = new[] { "REDUCED MOTION", "MOUVEMENT RÉDUIT", "WENIGER BEWEGUNG", "MOVIMIENTO REDUCIDO", "MOVIMENTO RIDOTTO", "動きを減らす", "움직임 줄이기" },
        ["ANIMAÇÕES SUAVES"] = new[] { "SMOOTH ANIMATIONS", "ANIMATIONS FLUIDES", "FLÜSSIGE ANIMATIONEN", "ANIMACIONES SUAVES", "ANIMAZIONI FLUIDE", "なめらかなアニメーション", "부드러운 애니메이션" },
        ["JOGAR"] = new[] { "PLAY", "JOUER", "SPIELEN", "JUGAR", "GIOCA", "プレイ", "플레이" },
        ["Jogar"] = new[] { "Play", "Jouer", "Spielen", "Jugar", "Gioca", "プレイ", "플레이" },
        ["ABRIR PASTA"] = new[] { "OPEN FOLDER", "OUVRIR LE DOSSIER", "ORDNER ÖFFNEN", "ABRIR CARPETA", "APRI CARTELLA", "フォルダーを開く", "폴더 열기" },
        ["ATUALIZAR"] = new[] { "UPDATE", "METTRE À JOUR", "AKTUALISIEREN", "ACTUALIZAR", "AGGIORNA", "アップデート", "업데이트" },
        ["MANUAL"] = new[] { "MANUAL", "MANUEL", "ANLEITUNG", "MANUAL", "MANUALE", "説明書", "설명서" },
        ["CAPA"] = new[] { "COVER", "JAQUETTE", "COVER", "PORTADA", "COPERTINA", "ジャケット", "표지" },
        ["Ativar ou silenciar som do launcher"] = new[] { "Turn the launcher's sound on or off", "Activer ou couper le son du launcher", "Launcher-Ton an/aus", "Activar o silenciar el sonido del launcher", "Attiva o disattiva l'audio del launcher", "ランチャーの音のオン/オフ", "런처 소리 켜기/끄기" },
        ["Clique para alternar a opção"] = new[] { "Click to change the option", "Cliquez pour changer l'option", "Klicken, um die Option zu ändern", "Haz clic para cambiar la opción", "Clicca per cambiare l'opzione", "クリックで切り替え", "클릭하여 변경" },
        ["ATUALIZANDO…"] = new[] { "UPDATING…", "MISE À JOUR…", "AKTUALISIERE…", "ACTUALIZANDO…", "AGGIORNAMENTO…", "アップデート中…", "업데이트 중…" },
        ["ATUALIZAR PARA {0}"] = new[] { "UPDATE TO {0}", "METTRE À JOUR VERS {0}", "AUF {0} AKTUALISIEREN", "ACTUALIZAR A {0}", "AGGIORNA A {0}", "{0} にアップデート", "{0}(으)로 업데이트" },
        ["PRÉVIA VISUAL  /  INICIALIZAÇÃO DESABILITADA"] = new[] { "VISUAL PREVIEW  /  LAUNCH DISABLED", "APERÇU VISUEL  /  LANCEMENT DÉSACTIVÉ", "VORSCHAU  /  START DEAKTIVIERT", "VISTA PREVIA  /  INICIO DESACTIVADO", "ANTEPRIMA  /  AVVIO DISATTIVATO", "プレビュー  /  起動は無効", "미리보기  /  실행 비활성화" },
        ["INSTALAÇÃO LOCAL"] = new[] { "LOCAL INSTALLATION", "INSTALLATION LOCALE", "LOKALE INSTALLATION", "INSTALACIÓN LOCAL", "INSTALLAZIONE LOCALE", "ローカル インストール", "로컬 설치" },
        ["ATUALIZAÇÃO {0} DISPONÍVEL"] = new[] { "UPDATE {0} AVAILABLE", "MISE À JOUR {0} DISPONIBLE", "UPDATE {0} VERFÜGBAR", "ACTUALIZACIÓN {0} DISPONIBLE", "AGGIORNAMENTO {0} DISPONIBILE", "アップデート {0} があります", "업데이트 {0} 사용 가능" },
        ["FECHE O JOGO ANTES DE ATUALIZAR"] = new[] { "CLOSE THE GAME BEFORE UPDATING", "FERMEZ LE JEU AVANT LA MISE À JOUR", "SPIEL VOR DEM UPDATE SCHLIESSEN", "CIERRA EL JUEGO ANTES DE ACTUALIZAR", "CHIUDI IL GIOCO PRIMA DI AGGIORNARE", "アップデート前にゲームを閉じてください", "업데이트 전에 게임을 닫으세요" },
        ["ATUALIZADO PARA {0}: REINICIANDO"] = new[] { "UPDATED TO {0}: RESTARTING", "MIS À JOUR VERS {0} : REDÉMARRAGE", "AUF {0} AKTUALISIERT: NEUSTART", "ACTUALIZADO A {0}: REINICIANDO", "AGGIORNATO A {0}: RIAVVIO", "{0} に更新しました: 再起動中", "{0}(으)로 업데이트됨: 다시 시작 중" },
        ["JOGO ENCERRADO"] = new[] { "GAME CLOSED", "JEU FERMÉ", "SPIEL BEENDET", "JUEGO CERRADO", "GIOCO CHIUSO", "ゲーム終了", "게임 종료됨" },
        ["OPERAÇÃO INICIADA"] = new[] { "OPERATION STARTED", "OPÉRATION LANCÉE", "OPERATION GESTARTET", "OPERACIÓN INICIADA", "OPERAZIONE AVVIATA", "作戦開始", "작전 개시" },
        ["AJUSTES"] = new[] { "LAUNCHER", "RÉGLAGES", "LAUNCHER-", "AJUSTES", "IMPOSTAZIONI", "ランチャー", "런처" },
        ["DO LAUNCHER"] = new[] { "SETTINGS", "DU LAUNCHER", "EINSTELLUNGEN", "DEL LAUNCHER", "DEL LAUNCHER", "設定", "설정" },
        ["CENTRAL"] = new[] { "OPERATIONS", "CENTRE", "EINSATZ-", "CENTRAL", "CENTRALE", "作戦", "작전" },
        ["DE OPERAÇÕES"] = new[] { "CENTER", "D'OPÉRATIONS", "ZENTRALE", "DE OPERACIONES", "OPERATIVA", "司令室", "사령실" },
        ["STATUS DO SISTEMA"] = new[] { "SYSTEM STATUS", "ÉTAT DU SYSTÈME", "SYSTEMSTATUS", "ESTADO DEL SISTEMA", "STATO DEL SISTEMA", "システム状態", "시스템 상태" },
        ["PRONTO PARA JOGAR"] = new[] { "READY TO PLAY", "PRÊT À JOUER", "BEREIT ZUM SPIELEN", "LISTO PARA JUGAR", "PRONTO A GIOCARE", "プレイ準備完了", "플레이 준비 완료" },
        ["VERIFICANDO ATUALIZAÇÕES"] = new[] { "CHECKING FOR UPDATES", "RECHERCHE DE MISES À JOUR", "SUCHE NACH UPDATES", "BUSCANDO ACTUALIZACIONES", "RICERCA AGGIORNAMENTI", "アップデートを確認中", "업데이트 확인 중" },
        ["ATUALIZAÇÃO {0}"] = new[] { "UPDATE {0}", "MISE À JOUR {0}", "UPDATE {0}", "ACTUALIZACIÓN {0}", "AGGIORNAMENTO {0}", "アップデート {0}", "업데이트 {0}" },
        ["ATUALIZANDO"] = new[] { "UPDATING", "MISE À JOUR", "AKTUALISIERE", "ACTUALIZANDO", "AGGIORNAMENTO", "アップデート中", "업데이트 중" },
        ["JOGO EM EXECUÇÃO"] = new[] { "GAME RUNNING", "JEU EN COURS", "SPIEL LÄUFT", "JUEGO EN CURSO", "GIOCO IN CORSO", "ゲーム実行中", "게임 실행 중" },
        ["MODO PRÉVIA"] = new[] { "PREVIEW MODE", "MODE APERÇU", "VORSCHAUMODUS", "MODO VISTA PREVIA", "MODALITÀ ANTEPRIMA", "プレビューモード", "미리보기 모드" },
        ["NÃO INSTALADO"] = new[] { "NOT INSTALLED", "NON INSTALLÉ", "NICHT INSTALLIERT", "NO INSTALADO", "NON INSTALLATO", "未インストール", "설치되지 않음" },
        ["EDIÇÃO"] = new[] { "EDITION", "ÉDITION", "EDITION", "EDICIÓN", "EDIZIONE", "エディション", "에디션" },
        ["Nenhuma instalação validada nesta prévia."] = new[] { "No validated installation in this preview.", "Aucune installation validée dans cet aperçu.", "Keine geprüfte Installation in dieser Vorschau.", "Ninguna instalación validada en esta vista previa.", "Nessuna installazione verificata in questa anteprima.", "このプレビューには確認済みのインストールがありません。", "이 미리보기에는 확인된 설치가 없습니다." },
        ["Discos e perfil vinculados à instalação local."] = new[] { "Discs and profile tied to this installation.", "Disques et profil liés à cette installation.", "Discs und Profil gehören zu dieser Installation.", "Discos y perfil vinculados a esta instalación.", "Dischi e profilo legati a questa installazione.", "ディスクとプロファイルはこのインストール専用です。", "디스크와 프로필이 이 설치에 연결되어 있습니다." },
        ["RENDERIZADOR"] = new[] { "RENDERER", "RENDU", "RENDERER", "RENDERIZADOR", "RENDERER", "レンダラー", "렌더러" },
        ["INICIALIZAÇÃO BLOQUEADA"] = new[] { "LAUNCH LOCKED", "LANCEMENT BLOQUÉ", "START GESPERRT", "INICIO BLOQUEADO", "AVVIO BLOCCATO", "起動ロック中", "실행 잠김" },
        ["PRONTO PARA INICIAR"] = new[] { "READY TO START", "PRÊT À DÉMARRER", "STARTBEREIT", "LISTO PARA INICIAR", "PRONTO ALL'AVVIO", "起動準備完了", "시작 준비 완료" },
        ["Disponível após validação da instalação."] = new[] { "Available once the installation is validated.", "Disponible après validation de l'installation.", "Verfügbar nach Prüfung der Installation.", "Disponible tras validar la instalación.", "Disponibile dopo la verifica dell'installazione.", "インストール確認後に利用できます。", "설치 확인 후 사용할 수 있습니다." },
        ["Use o botão Play ao lado da capa."] = new[] { "Use the Play button next to the cover.", "Utilisez le bouton Play à côté de la jaquette.", "Nutze die Play-Taste neben dem Cover.", "Usa el botón Play junto a la portada.", "Usa il pulsante Play accanto alla copertina.", "ジャケット横の再生ボタンで開始します。", "표지 옆의 재생 버튼을 누르세요." },
        ["Aplicados ao iniciar. O preset vale para o jogo inteiro, como no menu."] = new[] { "Applied at launch. A preset covers the whole game, as in the menu.", "Appliqués au lancement. Le préréglage vaut pour tout le jeu, comme dans le menu.", "Beim Start übernommen. Ein Preset gilt für das ganze Spiel, wie im Menü.", "Se aplican al iniciar. El preset vale para todo el juego, como en el menú.", "Applicate all'avvio. Il preset vale per tutto il gioco, come nel menu.", "起動時に適用。プリセットはメニューと同じくゲーム全体に適用されます。", "실행 시 적용됩니다. 프리셋은 메뉴처럼 게임 전체에 적용됩니다." },
        ["MSAA 2x: o dobro de pixels, sem MSAA. 8x: 4x MSAA + o dobro de pixels (beta)."] = new[] { "MSAA 2x: twice the pixels, no MSAA. 8x: 4x MSAA + twice the pixels (beta).", "MSAA 2x : deux fois plus de pixels, sans MSAA. 8x : 4x MSAA + deux fois plus de pixels (bêta).", "MSAA 2x: doppelte Pixel, ohne MSAA. 8x: 4x MSAA + doppelte Pixel (Beta).", "MSAA 2x: el doble de píxeles, sin MSAA. 8x: 4x MSAA + el doble de píxeles (beta).", "MSAA 2x: il doppio dei pixel, senza MSAA. 8x: 4x MSAA + il doppio dei pixel (beta).", "MSAA 2x: 2倍のピクセル（MSAAなし）。8x: 4x MSAA + 2倍のピクセル（ベータ）。", "MSAA 2x: 픽셀 2배, MSAA 없음. 8x: 4x MSAA + 픽셀 2배 (베타)." },
        ["ARQUIVOS"] = new[] { "FILES", "FICHIERS", "DATEIEN", "ARCHIVOS", "FILE", "ファイル", "파일" },
        ["01   Discos da edição"] = new[] { "01   The edition's discs", "01   Disques de l'édition", "01   Discs der Edition", "01   Discos de la edición", "01   Dischi dell'edizione", "01   エディションのディスク", "01   에디션 디스크" },
        ["02   Perfil e saves isolados"] = new[] { "02   Separate profile and saves", "02   Profil et sauvegardes séparés", "02   Eigenes Profil und Spielstände", "02   Perfil y partidas aparte", "02   Profilo e salvataggi separati", "02   独立したプロファイルとセーブ", "02   독립된 프로필과 세이브" },
        ["03   Recursos locais"] = new[] { "03   Local resources", "03   Ressources locales", "03   Lokale Ressourcen", "03   Recursos locales", "03   Risorse locali", "03   ローカルリソース", "03   로컬 리소스" },
        ["Disponível após instalação validada."] = new[] { "Available after a validated installation.", "Disponible après une installation validée.", "Verfügbar nach geprüfter Installation.", "Disponible tras una instalación validada.", "Disponibile dopo un'installazione verificata.", "確認済みインストール後に利用できます。", "확인된 설치 후 사용할 수 있습니다." },
        ["Pasta independente da instalação."] = new[] { "A folder of this installation alone.", "Un dossier propre à cette installation.", "Ein eigener Ordner dieser Installation.", "Una carpeta propia de esta instalación.", "Una cartella propria di questa installazione.", "このインストール専用のフォルダーです。", "이 설치 전용 폴더입니다." },
        ["CAPA / MANUAL"] = new[] { "COVER / MANUAL", "JAQUETTE / MANUEL", "COVER / ANLEITUNG", "PORTADA / MANUAL", "COPERTINA / MANUALE", "ジャケット / 説明書", "표지 / 설명서" },
        ["O idioma vale para o launcher e para o jogo. A região vem dos seus discos."] = new[] { "The language applies to the launcher and the game. The region comes from your discs.", "La langue s'applique au launcher et au jeu. La région vient de vos disques.", "Die Sprache gilt für Launcher und Spiel. Die Region kommt von deinen Discs.", "El idioma vale para el launcher y el juego. La región viene de tus discos.", "La lingua vale per il launcher e il gioco. La regione viene dai tuoi dischi.", "言語はランチャーとゲームに適用されます。地域はお使いのディスクで決まります。", "언어는 런처와 게임에 적용됩니다. 지역은 디스크에 따라 정해집니다." },
        ["SOM DO LAUNCHER"] = new[] { "LAUNCHER SOUND", "SON DU LAUNCHER", "LAUNCHER-TON", "SONIDO DEL LAUNCHER", "AUDIO DEL LAUNCHER", "ランチャーのサウンド", "런처 사운드" },
        ["Ativa os sons locais de navegação e seleção."] = new[] { "Turns on the navigation and selection sounds.", "Active les sons de navigation et de sélection.", "Schaltet Navigations- und Auswahltöne ein.", "Activa los sonidos de navegación y selección.", "Attiva i suoni di navigazione e selezione.", "ナビゲーションと選択の効果音をオンにします。", "탐색 및 선택 효과음을 켭니다." },
        ["O volume do jogo permanece independente."] = new[] { "The game's volume stays separate.", "Le volume du jeu reste indépendant.", "Die Spiellautstärke bleibt unabhängig.", "El volumen del juego es independiente.", "Il volume del gioco resta separato.", "ゲームの音量は別に設定されます。", "게임 볼륨은 별도로 유지됩니다." },
        ["Controle das transições e efeitos da interface."] = new[] { "Control of the interface's transitions and effects.", "Contrôle des transitions et effets de l'interface.", "Steuerung der Übergänge und Effekte.", "Control de las transiciones y efectos.", "Controllo di transizioni ed effetti.", "画面切り替えとエフェクトの設定です。", "화면 전환과 효과를 설정합니다." },
        ["Reduza o movimento para uma interface estática."] = new[] { "Reduce motion for a still interface.", "Réduisez le mouvement pour une interface fixe.", "Weniger Bewegung für eine ruhige Oberfläche.", "Reduce el movimiento para una interfaz estática.", "Riduci il movimento per un'interfaccia statica.", "動きを減らして静止した画面にします。", "움직임을 줄여 정적인 화면으로 만듭니다." },
        ["Projeto de fãs, não oficial."] = new[] { "Fan project, unofficial.", "Projet de fans, non officiel.", "Fanprojekt, inoffiziell.", "Proyecto de fans, no oficial.", "Progetto di fan, non ufficiale.", "非公式のファンプロジェクトです。", "비공식 팬 프로젝트입니다." },
        ["Marcas e artes de seus respectivos titulares."] = new[] { "Trademarks and art belong to their owners.", "Marques et illustrations à leurs détenteurs.", "Marken und Artwork gehören ihren Inhabern.", "Marcas y arte de sus respectivos titulares.", "Marchi e immagini dei rispettivi titolari.", "商標とアートは各権利者に帰属します。", "상표와 아트는 각 권리자에게 있습니다." },
        ["Atribuições e licenças acompanham o pacote."] = new[] { "Credits and licenses ship with the package.", "Crédits et licences sont fournis avec le paquet.", "Credits und Lizenzen liegen dem Paket bei.", "Créditos y licencias acompañan al paquete.", "Crediti e licenze sono inclusi nel pacchetto.", "クレジットとライセンスは同梱されています。", "크레딧과 라이선스가 함께 제공됩니다." },
        ["PRESET GRÁFICO"] = new[] { "GRAPHICS PRESET", "PRÉRÉGLAGE GRAPHIQUE", "GRAFIK-PRESET", "PRESET GRÁFICO", "PRESET GRAFICO", "グラフィックプリセット", "그래픽 프리셋" },
        ["RESOLUÇÃO INTERNA"] = new[] { "INTERNAL RESOLUTION", "RÉSOLUTION INTERNE", "INTERNE AUFLÖSUNG", "RESOLUCIÓN INTERNA", "RISOLUZIONE INTERNA", "内部解像度", "내부 해상도" },
        ["ANISOTRÓPICO"] = new[] { "ANISOTROPIC", "ANISOTROPE", "ANISOTROP", "ANISOTRÓPICO", "ANISOTROPICO", "異方性", "이방성" },
        ["QUADROS"] = new[] { "FRAME RATE", "IMAGES/S", "BILDRATE", "FOTOGRAMAS", "FOTOGRAMMI", "フレームレート", "프레임" },
        ["JANELA DO JOGO"] = new[] { "GAME WINDOW", "FENÊTRE DU JEU", "SPIELFENSTER", "VENTANA DEL JUEGO", "FINESTRA DEL GIOCO", "ゲームウィンドウ", "게임 창" },
        ["SHADERS ANTECIPADOS"] = new[] { "PRECOMPILED SHADERS", "SHADERS ANTICIPÉS", "VORAB-SHADER", "SHADERS ANTICIPADOS", "SHADER ANTICIPATI", "シェーダー事前準備", "셰이더 사전 컴파일" },
        ["TEXTURAS HD / CACHE"] = new[] { "HD TEXTURES / CACHE", "TEXTURES HD / CACHE", "HD-TEXTUREN / CACHE", "TEXTURAS HD / CACHÉ", "TEXTURE HD / CACHE", "HDテクスチャ / キャッシュ", "HD 텍스처 / 캐시" },
        ["PROPORÇÃO"] = new[] { "ASPECT RATIO", "FORMAT", "SEITENVERHÄLTNIS", "PROPORCIÓN", "PROPORZIONI", "アスペクト比", "화면 비율" },
        ["JANELA"] = new[] { "WINDOW", "FENÊTRE", "FENSTER", "VENTANA", "FINESTRA", "ウィンドウ", "창" },
        ["NATIVO / 30"] = new[] { "NATIVE / 30", "NATIF / 30", "NATIV / 30", "NATIVO / 30", "NATIVO / 30", "ネイティブ / 30", "네이티브 / 30" },
        ["TELA CHEIA"] = new[] { "FULLSCREEN", "PLEIN ÉCRAN", "VOLLBILD", "PANTALLA COMPLETA", "SCHERMO INTERO", "フルスクリーン", "전체 화면" },
        ["Vale para o launcher e para o jogo. Dá para trocar depois em Configurações."] = new[] { "Applies to the launcher and the game. You can change it later in Settings.", "S'applique au launcher et au jeu. Modifiable ensuite dans les Paramètres.", "Gilt für Launcher und Spiel. Später in den Einstellungen änderbar.", "Vale para el launcher y el juego. Puedes cambiarlo luego en Ajustes.", "Vale per il launcher e il gioco. Puoi cambiarla poi nelle Impostazioni.", "ランチャーとゲームに適用されます。後から設定で変更できます。", "런처와 게임에 적용됩니다. 나중에 설정에서 바꿀 수 있습니다." },

        ["VERIFICAR"] = new[] { "CHECK", "VÉRIFIER", "PRÜFEN", "BUSCAR", "VERIFICA", "確認", "확인" },
        ["NENHUMA ATUALIZAÇÃO NOVA"] = new[] { "NO NEW UPDATE", "AUCUNE NOUVELLE MISE À JOUR", "KEIN NEUES UPDATE", "NO HAY ACTUALIZACIONES NUEVAS", "NESSUN NUOVO AGGIORNAMENTO", "新しいアップデートはありません", "새 업데이트 없음" },
        ["Baixando "] = new[] { "Downloading ", "Téléchargement de ", "Lade ", "Descargando ", "Download di ", "ダウンロード中 ", "다운로드 중 " },
        ["Instalando "] = new[] { "Installing ", "Installation de ", "Installiere ", "Instalando ", "Installazione di ", "インストール中 ", "설치 중 " },
        ["Atualizado para "] = new[] { "Updated to ", "Mis à jour vers ", "Aktualisiert auf ", "Actualizado a ", "Aggiornato a ", "更新済み: ", "업데이트됨: " },
        // ---- installer
        ["ABRIR O LAUNCHER  ›"] = new[] { "OPEN THE LAUNCHER  ›", "OUVRIR LE LAUNCHER  ›", "LAUNCHER ÖFFNEN  ›", "ABRIR EL LAUNCHER  ›", "APRI IL LAUNCHER  ›", "ランチャーを開く  ›", "런처 열기  ›" },
        ["ALTERAR"] = new[] { "CHANGE", "MODIFIER", "ÄNDERN", "CAMBIAR", "CAMBIA", "変更", "변경" },
        ["Abra o launcher pela pasta onde o jogo foi instalado."] = new[] { "Open the launcher from the folder the game was installed to.", "Ouvrez le launcher depuis le dossier d'installation du jeu.", "Öffne den Launcher im Installationsordner des Spiels.", "Abre el launcher desde la carpeta donde se instaló el juego.", "Apri il launcher dalla cartella in cui è installato il gioco.", "ゲームをインストールしたフォルダーからランチャーを開いてください。", "게임을 설치한 폴더에서 런처를 여세요." },
        ["América do Norte"] = new[] { "North America", "Amérique du Nord", "Nordamerika", "Norteamérica", "Nord America", "北米", "북미" },
        ["Arraste as ISOs para a janela ou use PROCURAR. O par é achado sozinho."] = new[] { "Drag the ISOs onto the window or use BROWSE. The pair is found on its own.", "Glissez les ISO dans la fenêtre ou utilisez PARCOURIR. La paire est trouvée seule.", "ISOs ins Fenster ziehen oder DURCHSUCHEN nutzen. Das Paar wird selbst gefunden.", "Arrastra las ISO a la ventana o usa EXAMINAR. El par se encuentra solo.", "Trascina le ISO nella finestra o usa SFOGLIA. La coppia viene trovata da sola.", "ISOをウィンドウにドラッグするか「参照」を使います。2枚目は自動で見つかります。", "ISO를 창에 끌어 놓거나 찾아보기를 누르세요. 짝은 자동으로 찾습니다." },
        ["Atalho: "] = new[] { "Shortcut: ", "Raccourci : ", "Verknüpfung: ", "Acceso directo: ", "Collegamento: ", "ショートカット: ", "바로 가기: " },
        [" Atalho criado na Área de Trabalho."] = new[] { " Shortcut created on the Desktop.", " Raccourci créé sur le Bureau.", " Verknüpfung auf dem Desktop erstellt.", " Acceso directo creado en el Escritorio.", " Collegamento creato sul Desktop.", " デスクトップにショートカットを作成しました。", " 바탕 화면에 바로 가기를 만들었습니다." },
        ["CANCELAR"] = new[] { "CANCEL", "ANNULER", "ABBRECHEN", "CANCELAR", "ANNULLA", "キャンセル", "취소" },
        ["CENTRAL DE OPERAÇÕES"] = new[] { "OPERATIONS CENTER", "CENTRE D'OPÉRATIONS", "EINSATZZENTRALE", "CENTRAL DE OPERACIONES", "CENTRALE OPERATIVA", "作戦司令室", "작전 사령실" },
        ["Cada arquivo é conferido por SHA-256 enquanto é copiado. Nada fora da pasta nova é alterado."] = new[] { "Every file is checked by SHA-256 as it is copied. Nothing outside the new folder is changed.", "Chaque fichier est vérifié par SHA-256 pendant la copie. Rien hors du nouveau dossier n'est modifié.", "Jede Datei wird beim Kopieren per SHA-256 geprüft. Außerhalb des neuen Ordners ändert sich nichts.", "Cada archivo se verifica por SHA-256 al copiarse. Nada fuera de la carpeta nueva se modifica.", "Ogni file è verificato con SHA-256 durante la copia. Nulla fuori dalla nuova cartella viene modificato.", "各ファイルはコピー中にSHA-256で検証されます。新しいフォルダー以外は変更されません。", "모든 파일은 복사하면서 SHA-256으로 확인합니다. 새 폴더 밖은 바꾸지 않습니다." },
        ["Cancelando…"] = new[] { "Cancelling…", "Annulation…", "Abbrechen…", "Cancelando…", "Annullamento…", "キャンセル中…", "취소하는 중…" },
        ["Cancelar a instalação em andamento?"] = new[] { "Cancel the installation in progress?", "Annuler l'installation en cours ?", "Laufende Installation abbrechen?", "¿Cancelar la instalación en curso?", "Annullare l'installazione in corso?", "進行中のインストールをキャンセルしますか？", "진행 중인 설치를 취소할까요?" },
        ["Coreia"] = new[] { "Korea", "Corée", "Korea", "Corea", "Corea", "韓国", "한국" },
        ["Criar atalho na Área de Trabalho"] = new[] { "Create a Desktop shortcut", "Créer un raccourci sur le Bureau", "Desktop-Verknüpfung erstellen", "Crear acceso directo en el Escritorio", "Crea collegamento sul Desktop", "デスクトップにショートカットを作成", "바탕 화면에 바로 가기 만들기" },
        ["DESTINO (pasta nova)"] = new[] { "DESTINATION (new folder)", "DESTINATION (nouveau dossier)", "ZIEL (neuer Ordner)", "DESTINO (carpeta nueva)", "DESTINAZIONE (nuova cartella)", "インストール先（新しいフォルダー）", "설치 위치 (새 폴더)" },
        ["DESTINO"] = new[] { "DESTINATION", "DESTINATION", "ZIEL", "DESTINO", "DESTINAZIONE", "インストール先", "설치 위치" },
        ["DISCO 1"] = new[] { "DISC 1", "DISQUE 1", "DISC 1", "DISCO 1", "DISCO 1", "ディスク1", "디스크 1" },
        ["DISCO 2"] = new[] { "DISC 2", "DISQUE 2", "DISC 2", "DISCO 2", "DISCO 2", "ディスク2", "디스크 2" },
        ["DISCOS"] = new[] { "DISCS", "DISQUES", "DISCS", "DISCOS", "DISCHI", "ディスク", "디스크" },
        ["Disco 1"] = new[] { "Disc 1", "Disque 1", "Disc 1", "Disco 1", "Disco 1", "ディスク1", "디스크 1" },
        ["Disco 2"] = new[] { "Disc 2", "Disque 2", "Disc 2", "Disco 2", "Disco 2", "ディスク2", "디스크 2" },
        [" · disco "] = new[] { " · disc ", " · disque ", " · Disc ", " · disco ", " · disco ", " · ディスク", " · 디스크 " },
        ["EM OPERAÇÃO…"] = new[] { "IN OPERATION…", "EN OPÉRATION…", "IM EINSATZ…", "EN OPERACIÓN…", "IN OPERAZIONE…", "作戦中…", "작전 중…" },
        ["Edição "] = new[] { "Edition ", "Édition ", "Edition ", "Edición ", "Edizione ", "エディション ", "에디션 " },
        ["Edição detectada: "] = new[] { "Edition found: ", "Édition détectée : ", "Erkannte Edition: ", "Edición detectada: ", "Edizione rilevata: ", "検出したエディション: ", "감지된 에디션: " },
        [" (confirmada pelo hash na instalação)"] = new[] { " (confirmed by hash during installation)", " (confirmée par hash à l'installation)", " (per Hash bei der Installation bestätigt)", " (confirmada por hash en la instalación)", " (confermata dall'hash durante l'installazione)", "（インストール時にハッシュで確認）", " (설치 중 해시로 확인)" },
        [" instalada em:"] = new[] { " installed in:", " installée dans :", " installiert in:", " instalada en:", " installata in:", " のインストール先:", " 설치 위치:" },
        ["EDIÇÃO"] = new[] { "EDITION", "ÉDITION", "EDITION", "EDICIÓN", "EDIZIONE", "エディション", "에디션" },
        ["Em operação. O launcher volta quando o jogo fechar."] = new[] { "In operation. The launcher returns when the game closes.", "En opération. Le launcher revient à la fermeture du jeu.", "Im Einsatz. Der Launcher kehrt zurück, wenn das Spiel endet.", "En operación. El launcher vuelve al cerrar el juego.", "In operazione. Il launcher torna alla chiusura del gioco.", "作戦中。ゲームを閉じるとランチャーに戻ります。", "작전 중. 게임을 닫으면 런처로 돌아옵니다." },
        ["Escolha os dois discos"] = new[] { "Choose both discs", "Choisissez les deux disques", "Wähle beide Discs", "Elige los dos discos", "Scegli i due dischi", "2枚のディスクを選んでください", "디스크 두 장을 고르세요" },
        ["Europa"] = new[] { "Europe", "Europe", "Europa", "Europa", "Europa", "ヨーロッパ", "유럽" },
        ["FECHAR"] = new[] { "CLOSE", "FERMER", "SCHLIESSEN", "CERRAR", "CHIUDI", "閉じる", "닫기" },
        ["IDIOMA"] = new[] { "LANGUAGE", "LANGUE", "SPRACHE", "IDIOMA", "LINGUA", "言語", "언어" },
        ["INSTALAR  ›"] = new[] { "INSTALL  ›", "INSTALLER  ›", "INSTALLIEREN  ›", "INSTALAR  ›", "INSTALLA  ›", "インストール  ›", "설치  ›" },
        ["INSTALAÇÃO NÃO ENCONTRADA"] = new[] { "INSTALLATION NOT FOUND", "INSTALLATION INTROUVABLE", "INSTALLATION NICHT GEFUNDEN", "INSTALACIÓN NO ENCONTRADA", "INSTALLAZIONE NON TROVATA", "インストールが見つかりません", "설치를 찾을 수 없음" },
        ["INSTALAÇÃO"] = new[] { "INSTALLATION", "INSTALLATION", "INSTALLATION", "INSTALACIÓN", "INSTALLAZIONE", "インストール", "설치" },
        ["Imagens de disco (*.iso;*.gcm)|*.iso;*.gcm|Todos os arquivos|*.*"] = new[] { "Disc images (*.iso;*.gcm)|*.iso;*.gcm|All files|*.*", "Images disque (*.iso;*.gcm)|*.iso;*.gcm|Tous les fichiers|*.*", "Disc-Images (*.iso;*.gcm)|*.iso;*.gcm|Alle Dateien|*.*", "Imágenes de disco (*.iso;*.gcm)|*.iso;*.gcm|Todos los archivos|*.*", "Immagini disco (*.iso;*.gcm)|*.iso;*.gcm|Tutti i file|*.*", "ディスクイメージ (*.iso;*.gcm)|*.iso;*.gcm|すべてのファイル|*.*", "디스크 이미지 (*.iso;*.gcm)|*.iso;*.gcm|모든 파일|*.*" },
        ["Instalar"] = new[] { "Install", "Installer", "Installieren", "Instalar", "Installa", "インストール", "설치" },
        ["Instalação cancelada: nada foi deixado no destino."] = new[] { "Installation cancelled: nothing was left in the destination.", "Installation annulée : rien n'a été laissé dans la destination.", "Installation abgebrochen: am Ziel blieb nichts zurück.", "Instalación cancelada: no quedó nada en el destino.", "Installazione annullata: nulla è rimasto nella destinazione.", "インストールをキャンセルしました。インストール先には何も残っていません。", "설치를 취소했습니다. 설치 위치에 남은 것은 없습니다." },
        ["Instalação concluída e conferida."] = new[] { "Installation finished and verified.", "Installation terminée et vérifiée.", "Installation abgeschlossen und geprüft.", "Instalación terminada y verificada.", "Installazione completata e verificata.", "インストールが完了し、検証しました。", "설치를 마치고 확인했습니다." },
        ["Japão"] = new[] { "Japan", "Japon", "Japan", "Japón", "Giappone", "日本", "일본" },
        ["JOGAR  ›"] = new[] { "PLAY  ›", "JOUER  ›", "SPIELEN  ›", "JUGAR  ›", "GIOCA  ›", "プレイ  ›", "플레이  ›" },
        ["Jogo encerrado."] = new[] { "Game closed.", "Jeu fermé.", "Spiel beendet.", "Juego cerrado.", "Gioco chiuso.", "ゲームを終了しました。", "게임이 종료되었습니다." },
        ["LICENÇAS"] = new[] { "LICENSES", "LICENCES", "LIZENZEN", "LICENCIAS", "LICENZE", "ライセンス", "라이선스" },
        ["Não parece um disco do jogo"] = new[] { "This does not look like a game disc", "Ceci ne ressemble pas à un disque du jeu", "Das sieht nicht nach einer Spiel-Disc aus", "No parece un disco del juego", "Non sembra un disco del gioco", "ゲームのディスクではないようです", "게임 디스크가 아닌 것 같습니다" },
        ["OPERAÇÃO PRONTA"] = new[] { "OPERATION READY", "OPÉRATION PRÊTE", "EINSATZBEREIT", "OPERACIÓN LISTA", "OPERAZIONE PRONTA", "作戦準備完了", "작전 준비 완료" },
        ["Onde instalar (uma pasta MGSTT-2.1 nova é criada dentro)"] = new[] { "Where to install (a new MGSTT-2.1 folder is created inside)", "Où installer (un nouveau dossier MGSTT-2.1 est créé dedans)", "Installationsort (darin wird ein neuer Ordner MGSTT-2.1 erstellt)", "Dónde instalar (se crea dentro una carpeta MGSTT-2.1 nueva)", "Dove installare (dentro viene creata una nuova cartella MGSTT-2.1)", "インストール先（中に新しい MGSTT-2.1 フォルダーを作成）", "설치 위치 (안에 새 MGSTT-2.1 폴더를 만듭니다)" },
        ["Os saves ficam em Profile\\saves dentro dessa pasta."] = new[] { "Saves live in Profile\\saves inside that folder.", "Les sauvegardes sont dans Profile\\saves de ce dossier.", "Spielstände liegen in Profile\\saves in diesem Ordner.", "Las partidas están en Profile\\saves dentro de esa carpeta.", "I salvataggi sono in Profile\\saves dentro quella cartella.", "セーブはそのフォルダー内の Profile\\saves にあります。", "세이브는 그 폴더 안의 Profile\\saves에 있습니다." },
        ["PASTA DE SAVES"] = new[] { "SAVES FOLDER", "DOSSIER DES SAUVEGARDES", "SPIELSTAND-ORDNER", "CARPETA DE PARTIDAS", "CARTELLA SALVATAGGI", "セーブフォルダー", "세이브 폴더" },
        ["PREPARAR OPERAÇÃO"] = new[] { "PREPARE OPERATION", "PRÉPARER L'OPÉRATION", "EINSATZ VORBEREITEN", "PREPARAR OPERACIÓN", "PREPARA OPERAZIONE", "作戦準備", "작전 준비" },
        ["PROCURAR"] = new[] { "BROWSE", "PARCOURIR", "DURCHSUCHEN", "EXAMINAR", "SFOGLIA", "参照", "찾아보기" },
        ["■ Pronto."] = new[] { "■ Ready.", "■ Prêt.", "■ Bereit.", "■ Listo.", "■ Pronto.", "■ 準備完了。", "■ 준비 완료." },
        ["Espaço: precisa de {0:0.0} GB · livre {1:0.0} GB em {2}"] = new[] { "Space: needs {0:0.0} GB · {1:0.0} GB free on {2}", "Espace : {0:0.0} Go requis · {1:0.0} Go libres sur {2}", "Speicher: {0:0.0} GB nötig · {1:0.0} GB frei auf {2}", "Espacio: necesita {0:0.0} GB · {1:0.0} GB libres en {2}", "Spazio: servono {0:0.0} GB · {1:0.0} GB liberi su {2}", "必要な空き容量 {0:0.0} GB · {2} の空き {1:0.0} GB", "필요한 공간 {0:0.0} GB · {2}의 여유 공간 {1:0.0} GB" },
        ["   ·   faltam {0}"] = new[] { "   ·   {0} left", "   ·   reste {0}", "   ·   noch {0}", "   ·   faltan {0}", "   ·   mancano {0}", "   ·   残り {0}", "   ·   남은 시간 {0}" },
        // progress phases
        ["Copiando e conferindo o Disco 1"] = new[] { "Copying and checking Disc 1", "Copie et vérification du disque 1", "Disc 1 wird kopiert und geprüft", "Copiando y verificando el disco 1", "Copia e verifica del disco 1", "ディスク1をコピーして検証中", "디스크 1 복사 및 확인 중" },
        ["Copiando e conferindo o Disco 2"] = new[] { "Copying and checking Disc 2", "Copie et vérification du disque 2", "Disc 2 wird kopiert und geprüft", "Copiando y verificando el disco 2", "Copia e verifica del disco 2", "ディスク2をコピーして検証中", "디스크 2 복사 및 확인 중" },
        ["Instalando a edição "] = new[] { "Installing the edition ", "Installation de l'édition ", "Installiere Edition ", "Instalando la edición ", "Installazione dell'edizione ", "エディションをインストール中 ", "에디션 설치 중 " },
        ["Baixando o pacote "] = new[] { "Downloading pack ", "Téléchargement du paquet ", "Lade Paket ", "Descargando el paquete ", "Download del pacchetto ", "パックをダウンロード中 ", "팩 다운로드 중 " },
        ["Lendo o pacote "] = new[] { "Reading pack ", "Lecture du paquet ", "Lese Paket ", "Leyendo el paquete ", "Lettura del pacchetto ", "パックを読み込み中 ", "팩 읽는 중 " },
        ["Descompactando "] = new[] { "Unpacking ", "Décompression de ", "Entpacke ", "Descomprimiendo ", "Estrazione di ", "展開中 ", "압축 해제 중 " },
        ["Montando os mods a partir dos seus discos"] = new[] { "Building the mods from your discs", "Création des mods à partir de vos disques", "Mods werden aus deinen Discs erstellt", "Creando los mods a partir de tus discos", "Creazione delle mod dai tuoi dischi", "お使いのディスクからMODを作成中", "디스크에서 모드를 만드는 중" },
        ["Montando as cenas a 60 quadros"] = new[] { "Building the 60 fps cutscenes", "Création des cinématiques à 60 i/s", "60-FPS-Zwischensequenzen werden erstellt", "Creando las cinemáticas a 60 fps", "Creazione dei filmati a 60 fps", "60fpsのムービーを作成中", "60fps 컷신을 만드는 중" },
        ["Preparando o perfil"] = new[] { "Preparing the profile", "Préparation du profil", "Profil wird vorbereitet", "Preparando el perfil", "Preparazione del profilo", "プロファイルを準備中", "프로필 준비 중" },
        ["Instalação concluída"] = new[] { "Installation finished", "Installation terminée", "Installation abgeschlossen", "Instalación terminada", "Installazione completata", "インストール完了", "설치 완료" },
    };
}
