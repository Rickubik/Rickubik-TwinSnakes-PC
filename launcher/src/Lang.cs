// MGSTT 2.1 - the launcher's and installer's own language, asked on the first start.
// One choice for the launcher and the game (settings.ini language=). Kept in Profile\launcher.ini as ui_language=.
// Keys are the Portuguese texts as written in the code; a missing translation shows the Portuguese one.
// MGSTT_UI_LANG=<code>: force a language (tests); MGSTT_ASK_LANG=1: ask again even when one is saved.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;

static class Lang
{
    public static readonly string[] Codes = { "pt-br", "en", "fr", "de", "es", "it", "ja", "ko" };
    public static readonly string[] Names = { "PORTUGUÊS (BR)", "ENGLISH",  "FRANÇAIS", "DEUTSCH",
                                              "ESPAÑOL",        "ITALIANO", "日本語",   "한국어" };
    // the picker's title, in every language (the player may read none of the others)
    public static readonly string[] PickTitle = { "ESCOLHA O IDIOMA",     "CHOOSE YOUR LANGUAGE",
                                                  "CHOISISSEZ LA LANGUE", "SPRACHE WÄHLEN",
                                                  "ELIGE EL IDIOMA",      "SCEGLI LA LINGUA",
                                                  "言語を選択",           "언어 선택" };
    public static string Code = "pt-br";
    public static int Index => Math.Max(0, Array.IndexOf(Codes, Code));

    public static string S(string pt)
    {
        if (pt == null || Code == "pt-br") return pt;
        int i = Array.IndexOf(Codes, Code) - 1;
        if (i >= 0 && T.TryGetValue(pt, out var t) && i < t.Length && !string.IsNullOrEmpty(t[i])) return t[i];
        // "prefix: detail" (an error with a file name or Windows' own text after it): the prefix translated, the rest
        // looked up on its own
        if (i >= 0)
            foreach (var k in Prefixes)
                if (pt.Length > k.Length && pt.StartsWith(k, StringComparison.Ordinal))
                    return S(k) + S(pt.Substring(k.Length));
        return pt;
    }
    static string[] prefixes;
    static string[] Prefixes => prefixes ??=
        T.Keys.Where(k => k.EndsWith(": ") || k.EndsWith(" ")).OrderByDescending(k => k.Length).ToArray();
    public static string F(string pt, params object[] a) => string.Format(S(pt), a);

    // the installer's progress phases: fixed texts and "prefix + name"
    static readonly string[] PhasePrefixes = { "Baixando o pacote ",   "Lendo o pacote ", "Descompactando ",
                                               "Instalando a edição ", "Baixando ",       "Instalando ",
                                               "Atualizado para " };
    public static string Phase(string p)
    {
        if (string.IsNullOrEmpty(p) || Code == "pt-br") return p;
        foreach (var pre in PhasePrefixes)
            if (p.StartsWith(pre, StringComparison.Ordinal)) return S(pre) + p.Substring(pre.Length);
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
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
        return null;
    }
    // the language at the launcher's start: MGSTT_UI_LANG (tests) first; else, once one was chosen (saved), the
    // game's (settings.ini language=, which the game's own menu writes) over the launcher's saved one; null: ask
    public static string Pick(string game, string saved)
    {
        string forced = Environment.GetEnvironmentVariable("MGSTT_UI_LANG");
        if (Array.IndexOf(Codes, forced) >= 0) return forced;
        if (saved == null) return null;
        return Array.IndexOf(Codes, game) >= 0 ? game : saved;
    }
    // launcher.ini keeps its other keys (launcher_window=...)
    public static void SetIni(string profileDir, string key, string value)
    {
        if (profileDir == null) return;
        try
        {
            string p = Path.Combine(profileDir, "launcher.ini");
            var lines = new List<string>();
            if (File.Exists(p))
                foreach (var l in File.ReadAllLines(p))
                    if (l.Length > 0 && !l.StartsWith(key + "=", StringComparison.Ordinal)) lines.Add(l);
            lines.Add(key + "=" + value);
            Directory.CreateDirectory(profileDir);
            File.WriteAllText(p, string.Join("\r\n", lines) + "\r\n", new UTF8Encoding(false));
        }
        catch (Exception ignored)
        {
            Err.Ignore(ignored);
        }
    }

    //                                       en, fr, de, es, it, ja, ko
    static readonly Dictionary<string, string[]> T = new Dictionary<string, string[]>(StringComparer.Ordinal) {
        // ---- the problem report's window and notice (ReportWizard.cs, ReportNotice.cs, ReportData.cs)
        ["Relatar um problema fica ativo enquanto o jogo estiver em beta."] = new[] {
            "Reporting a problem stays on while the game is in beta.",
            "Le signalement reste actif tant que le jeu est en bêta.",
            "Problem melden bleibt aktiv, solange das Spiel in der Beta ist.",
            "Informar de un problema seguirá activo mientras el juego esté en beta.",
            "La segnalazione resta attiva finché il gioco è in beta.",
            "問題の報告は、ゲームがベータ版の間ご利用いただけます。",
            "문제 신고는 게임이 베타인 동안 계속 제공됩니다." },
        ["COMO FUNCIONA"] = new[] {
            "HOW IT WORKS",
            "COMMENT ÇA MARCHE",
            "SO GEHT'S",
            "CÓMO FUNCIONA",
            "COME FUNZIONA",
            "使い方",
            "사용 방법" },
        ["Lendo as jogatinas…"] = new[] {
            "Reading your sessions…",
            "Lecture de vos parties…",
            "Deine Sitzungen werden gelesen…",
            "Leyendo tus sesiones…",
            "Lettura delle sessioni…",
            "プレイ記録を読み込み中…",
            "플레이 기록을 읽는 중…" },
        ["Jogatina"] = new[] {
            "Session",
            "Partie",
            "Sitzung",
            "Sesión",
            "Sessione",
            "プレイ記録",
            "플레이 기록" },
        ["Save state"] = new[] {
            "Save state",
            "Sauvegarde d'état",
            "Speicherstand",
            "Estado guardado",
            "Stato salvato",
            "ステートセーブ",
            "상태 저장" },
        ["O que houve"] = new[] {
            "What happened",
            "Ce qui s'est passé",
            "Was passiert ist",
            "Qué pasó",
            "Cosa è successo",
            "起きたこと",
            "무슨 일이" },
        ["Enviar"] = new[] {
            "Send",
            "Envoyer",
            "Senden",
            "Enviar",
            "Invia",
            "送信",
            "보내기" },
        ["Em qual jogatina aconteceu?"] = new[] {
            "Which session did it happen in?",
            "Dans quelle partie est-ce arrivé ?",
            "In welcher Sitzung ist es passiert?",
            "¿En qué sesión ocurrió?",
            "In quale sessione è successo?",
            "どのプレイで起きましたか？",
            "어느 플레이에서 발생했나요?" },
        ["A mais recente já está marcada. O registro dela vai junto, sem pastas nem nomes."] = new[] {
            "The latest one is already chosen. Its log goes along, without folders or names.",
            "La plus récente est déjà choisie. Son journal est joint, sans dossiers ni noms.",
            "Die neueste ist schon ausgewählt. Ihr Protokoll wird beigelegt, ohne Ordner und Namen.",
            "La más reciente ya está marcada. Su registro va incluido, sin carpetas ni nombres.",
            "La più recente è già selezionata. Il suo log viene allegato, senza cartelle né nomi.",
            "最新のものが選ばれています。そのログを、フォルダーや名前を除いて添付します。",
            "가장 최근 기록이 선택되어 있습니다. 폴더와 이름을 뺀 로그가 함께 첨부됩니다." },
        ["O jogo não fechou normalmente da última vez. Essa jogatina já está marcada."] = new[] {
            "The game did not close normally last time. That session is already chosen.",
            "Le jeu ne s'est pas fermé normalement la dernière fois. Cette partie est déjà choisie.",
            "Das Spiel wurde zuletzt nicht normal beendet. Diese Sitzung ist schon ausgewählt.",
            "El juego no se cerró con normalidad la última vez. Esa sesión ya está marcada.",
            "L'ultima volta il gioco non si è chiuso normalmente. Quella sessione è già selezionata.",
            "前回、ゲームが正常に終了しませんでした。そのプレイが選ばれています。",
            "지난번에 게임이 정상적으로 종료되지 않았습니다. 해당 기록이 선택되어 있습니다." },
        ["Nenhuma jogatina registrada ainda. Dá para relatar mesmo assim: conte o que houve nos próximos passos."] = new[] {
            "No session recorded yet. You can still report: say what happened in the next steps.",
            "Aucune partie enregistrée pour l'instant. Vous pouvez quand même signaler : racontez la suite aux étapes suivantes.",
            "Noch keine Sitzung aufgezeichnet. Du kannst trotzdem melden: Beschreibe es in den nächsten Schritten.",
            "Aún no hay sesiones registradas. Puedes informar igualmente: cuenta qué pasó en los pasos siguientes.",
            "Nessuna sessione registrata finora. Puoi segnalare comunque: racconta cosa è successo nei prossimi passi.",
            "プレイ記録はまだありません。このまま報告できます。次の手順で内容を書いてください。",
            "아직 플레이 기록이 없습니다. 그래도 신고할 수 있습니다. 다음 단계에서 내용을 적어 주세요." },
        ["Hoje"] = new[] {
            "Today",
            "Aujourd'hui",
            "Heute",
            "Hoy",
            "Oggi",
            "今日",
            "오늘" },
        ["Ontem"] = new[] {
            "Yesterday",
            "Hier",
            "Gestern",
            "Ayer",
            "Ieri",
            "昨日",
            "어제" },
        ["save states: {0}"] = new[] {
            "save states: {0}",
            "sauvegardes d'état : {0}",
            "Speicherstände: {0}",
            "estados guardados: {0}",
            "stati salvati: {0}",
            "ステートセーブ：{0}",
            "상태 저장: {0}" },
        ["ABERTA AGORA"] = new[] {
            "OPEN NOW",
            "EN COURS",
            "LÄUFT GERADE",
            "ABIERTA AHORA",
            "APERTA ORA",
            "プレイ中",
            "실행 중" },
        ["PAROU DE REPENTE"] = new[] {
            "STOPPED SUDDENLY",
            "ARRÊT SOUDAIN",
            "PLÖTZLICH BEENDET",
            "SE PARÓ DE GOLPE",
            "INTERROTTA",
            "突然停止",
            "갑자기 멈춤" },
        ["FECHOU COM ERRO"] = new[] {
            "CLOSED WITH ERROR",
            "FERMÉ SUR ERREUR",
            "MIT FEHLER BEENDET",
            "CERRÓ CON ERROR",
            "CHIUSA CON ERRORE",
            "エラーで終了",
            "오류로 종료" },
        ["ÚLTIMA"] = new[] {
            "LATEST",
            "DERNIÈRE",
            "LETZTE",
            "ÚLTIMA",
            "ULTIMA",
            "最新",
            "최근" },
        ["NORMAL"] = new[] {
            "NORMAL",
            "NORMALE",
            "NORMAL",
            "NORMAL",
            "NORMALE",
            "正常終了",
            "정상" },
        ["Quer anexar um save state?"] = new[] {
            "Attach a save state?",
            "Joindre une sauvegarde d'état ?",
            "Einen Speicherstand beilegen?",
            "¿Quieres adjuntar un estado guardado?",
            "Vuoi allegare uno stato salvato?",
            "ステートセーブを添付しますか？",
            "상태 저장을 첨부할까요?" },
        ["Opcional. Ele leva a gente direto para o momento do problema. Vai protegido: só o projeto consegue abrir."] = new[] {
            "Optional. It takes us straight to the moment of the problem. It goes protected: only the project can open it.",
            "Facultatif. Elle nous amène droit au moment du problème. Elle est protégée : seul le projet peut l'ouvrir.",
            "Optional. Er bringt uns direkt zum Moment des Problems. Er wird geschützt: Nur das Projekt kann ihn öffnen.",
            "Opcional. Nos lleva directo al momento del problema. Va protegido: solo el proyecto puede abrirlo.",
            "Facoltativo. Ci porta dritti al momento del problema. È protetto: solo il progetto può aprirlo.",
            "任意です。問題が起きた瞬間をそのまま確認できます。保護されており、開けるのはプロジェクトだけです。",
            "선택 사항입니다. 문제가 생긴 순간을 바로 확인할 수 있습니다. 보호되어 프로젝트만 열 수 있습니다." },
        ["O jeito mais fácil: na hora do problema, pause o jogo (Select) e escolha RELATAR PROBLEMA. O jogo guarda aquele instante sozinho e abre esta janela."] = new[] {
            "The easiest way: when the problem shows, pause the game (Select) and choose REPORT A PROBLEM. The game keeps that moment by itself and opens this window.",
            "Le plus simple : au moment du problème, mettez le jeu en pause (Select) et choisissez SIGNALER UN PROBLÈME. Le jeu garde cet instant tout seul et ouvre cette fenêtre.",
            "Am einfachsten: Pausiere beim Problem das Spiel (Select) und wähle PROBLEM MELDEN. Das Spiel hält den Moment selbst fest und öffnet dieses Fenster.",
            "Lo más fácil: cuando ocurra, pausa el juego (Select) y elige INFORMAR DE UN PROBLEMA. El juego guarda ese instante solo y abre esta ventana.",
            "Il modo più facile: al momento del problema, metti in pausa il gioco (Select) e scegli SEGNALA UN PROBLEMA. Il gioco conserva quell'istante da solo e apre questa finestra.",
            "いちばん簡単な方法：問題が起きたら、ゲームをポーズ（Select）して「問題を報告」を選びます。その瞬間が自動で保存され、この画面が開きます。",
            "가장 쉬운 방법: 문제가 생기면 게임을 일시 정지(Select)하고 문제 신고를 선택하세요. 그 순간이 자동으로 저장되고 이 창이 열립니다." },
        ["Sem save state"] = new[] {
            "No save state",
            "Sans sauvegarde d'état",
            "Ohne Speicherstand",
            "Sin estado guardado",
            "Senza stato salvato",
            "ステートセーブなし",
            "상태 저장 없음" },
        ["Só o registro da jogatina e as configurações."] = new[] {
            "Only the session's log and the settings.",
            "Seulement le journal de la partie et les réglages.",
            "Nur das Protokoll der Sitzung und die Einstellungen.",
            "Solo el registro de la sesión y los ajustes.",
            "Solo il log della sessione e le impostazioni.",
            "プレイのログと設定だけを送ります。",
            "플레이 로그와 설정만 보냅니다." },
        ["MOMENTO MARCADO"] = new[] {
            "MARKED MOMENT",
            "MOMENT MARQUÉ",
            "MARKIERTER MOMENT",
            "MOMENTO MARCADO",
            "MOMENTO SEGNATO",
            "記録した瞬間",
            "표시한 순간" },
        ["DESTA JOGATINA"] = new[] {
            "THIS SESSION",
            "CETTE PARTIE",
            "DIESE SITZUNG",
            "DE ESTA SESIÓN",
            "QUESTA SESSIONE",
            "このプレイ",
            "이 플레이" },
        ["AUTOMÁTICO"] = new[] {
            "AUTOMATIC",
            "AUTOMATIQUE",
            "AUTOMATISCH",
            "AUTOMÁTICO",
            "AUTOMATICO",
            "自動",
            "자동" },
        ["O que aconteceu?"] = new[] {
            "What happened?",
            "Que s'est-il passé ?",
            "Was ist passiert?",
            "¿Qué pasó?",
            "Cosa è successo?",
            "何が起きましたか？",
            "무슨 일이 있었나요?" },
        ["Escreva no seu idioma, do seu jeito. Tudo aqui é opcional e dá para mudar antes de enviar."] = new[] {
            "Write in your language, your way. Everything here is optional, and you can change it before sending.",
            "Écrivez dans votre langue, à votre façon. Tout est facultatif ici et modifiable avant l'envoi.",
            "Schreib in deiner Sprache, wie du willst. Alles hier ist optional und lässt sich vor dem Senden ändern.",
            "Escribe en tu idioma, a tu manera. Todo aquí es opcional y se puede cambiar antes de enviar.",
            "Scrivi nella tua lingua, come vuoi. Qui è tutto facoltativo e puoi cambiarlo prima di inviare.",
            "お好きな言語で自由に書いてください。すべて任意で、送信前に変更できます。",
            "편한 언어로 자유롭게 적어 주세요. 모두 선택 사항이며 보내기 전에 바꿀 수 있습니다." },
        ["Fechou ou travou"] = new[] {
            "Crash or freeze",
            "Plantage ou blocage",
            "Absturz / Hänger",
            "Cierre o bloqueo",
            "Crash o blocco",
            "強制終了・停止",
            "종료 또는 멈춤" },
        ["Imagem"] = new[] {
            "Picture",
            "Image",
            "Bild",
            "Imagen",
            "Immagine",
            "映像",
            "화면" },
        ["Som"] = new[] {
            "Sound",
            "Son",
            "Ton",
            "Sonido",
            "Audio",
            "音",
            "소리" },
        ["Durante o jogo"] = new[] {
            "Gameplay",
            "En jeu",
            "Im Spiel",
            "Durante el juego",
            "Durante il gioco",
            "プレイ中",
            "플레이 중" },
        ["Cenas"] = new[] {
            "Cutscenes",
            "Cinématiques",
            "Zwischenszenen",
            "Escenas",
            "Filmati",
            "ムービー",
            "컷신" },
        ["Codec"] = new[] {
            "Codec",
            "Codec",
            "Codec",
            "Códec",
            "Codec",
            "無線",
            "무전" },
        ["Controle"] = new[] {
            "Controller",
            "Manette",
            "Controller",
            "Mando",
            "Controller",
            "コントローラー",
            "컨트롤러" },
        ["Lentidão"] = new[] {
            "Slowness",
            "Lenteur",
            "Ruckeln",
            "Lentitud",
            "Lentezza",
            "動作が重い",
            "느려짐" },
        ["Menus e saves"] = new[] {
            "Menus and saves",
            "Menus et sauv.",
            "Menüs, Stände",
            "Menús y partidas",
            "Menu e salvataggi",
            "メニュー・セーブ",
            "메뉴·세이브" },
        ["Tradução"] = new[] {
            "Translation",
            "Traduction",
            "Übersetzung",
            "Traducción",
            "Traduzione",
            "翻訳",
            "번역" },
        ["CONTE COM SUAS PALAVRAS"] = new[] {
            "IN YOUR OWN WORDS",
            "AVEC VOS MOTS",
            "IN DEINEN WORTEN",
            "CON TUS PALABRAS",
            "CON PAROLE TUE",
            "内容",
            "내용" },
        ["ACONTECE SEMPRE?"] = new[] {
            "DOES IT ALWAYS HAPPEN?",
            "EST-CE SYSTÉMATIQUE ?",
            "PASSIERT ES IMMER?",
            "¿PASA SIEMPRE?",
            "SUCCEDE SEMPRE?",
            "毎回起きますか？",
            "매번 발생하나요?" },
        ["Sempre"] = new[] {
            "Every time",
            "Toujours",
            "Immer",
            "Siempre",
            "Sempre",
            "毎回",
            "항상" },
        ["Às vezes"] = new[] {
            "Sometimes",
            "Parfois",
            "Manchmal",
            "A veces",
            "A volte",
            "ときどき",
            "가끔" },
        ["Uma vez"] = new[] {
            "Once",
            "Une fois",
            "Einmal",
            "Una vez",
            "Una volta",
            "一度だけ",
            "한 번" },
        ["Não deu para criar o relatório."] = new[] {
            "The report could not be made.",
            "Le rapport n'a pas pu être créé.",
            "Der Bericht konnte nicht erstellt werden.",
            "No se pudo crear el informe.",
            "Non è stato possibile creare il report.",
            "レポートを作成できませんでした。",
            "보고서를 만들 수 없습니다." },
        ["Montando o relatório…"] = new[] {
            "Making the report…",
            "Création du rapport…",
            "Bericht wird erstellt…",
            "Creando el informe…",
            "Creazione del report…",
            "レポートを作成中…",
            "보고서를 만드는 중…" },
        ["Pronto! Agora é só enviar."] = new[] {
            "Ready! Now just send it.",
            "C'est prêt ! Il ne reste qu'à envoyer.",
            "Fertig! Jetzt nur noch senden.",
            "¡Listo! Ahora solo hay que enviarlo.",
            "Pronto! Ora basta inviarlo.",
            "準備完了！あとは送るだけです。",
            "준비 완료! 이제 보내기만 하면 됩니다." },
        ["São {0} arquivos .zip, porque o GitHub aceita até 25 MB em cada um: arraste todos."] = new[] {
            "There are {0} .zip files, because GitHub takes up to 25 MB in each: drag them all.",
            "Il y a {0} fichiers .zip, car GitHub accepte 25 Mo au plus par fichier : glissez-les tous.",
            "Es sind {0} .zip-Dateien, weil GitHub höchstens 25 MB pro Datei annimmt: Zieh alle hinein.",
            "Son {0} archivos .zip, porque GitHub acepta hasta 25 MB en cada uno: arrástralos todos.",
            "Sono {0} file .zip, perché GitHub accetta fino a 25 MB per file: trascinali tutti.",
            "GitHubは1ファイル25 MBまでのため、.zip は{0}個あります。すべてドラッグしてください。",
            "GitHub는 파일당 25 MB까지만 받으므로 .zip 파일이 {0}개입니다. 모두 끌어다 놓으세요." },
        ["Nada foi enviado ainda: quem envia é você."] = new[] {
            "Nothing has been sent yet: you are the one who sends it.",
            "Rien n'a encore été envoyé : c'est vous qui envoyez.",
            "Noch wurde nichts gesendet: Das machst du selbst.",
            "Aún no se ha enviado nada: lo envías tú.",
            "Non è stato ancora inviato nulla: sei tu a inviarlo.",
            "まだ何も送信されていません。送信するのはあなたです。",
            "아직 아무것도 보내지 않았습니다. 직접 보내셔야 합니다." },
        ["Clique em ABRIR O GITHUB: o formulário abre já preenchido e a pasta mostra o seu arquivo. Precisa de uma conta do GitHub."] = new[] {
            "Click OPEN GITHUB: the form opens already filled in and the folder shows your file. You need a GitHub account.",
            "Cliquez sur OUVRIR GITHUB : le formulaire s'ouvre déjà rempli et le dossier montre votre fichier. Il faut un compte GitHub.",
            "Klick auf GITHUB ÖFFNEN: Das Formular öffnet sich ausgefüllt und der Ordner zeigt deine Datei. Du brauchst ein GitHub-Konto.",
            "Haz clic en ABRIR GITHUB: el formulario se abre ya rellenado y la carpeta muestra tu archivo. Necesitas una cuenta de GitHub.",
            "Fai clic su APRI GITHUB: il modulo si apre già compilato e la cartella mostra il tuo file. Serve un account GitHub.",
            "「GITHUBを開く」をクリック：入力済みのフォームと、ファイルのあるフォルダーが開きます。GitHubのアカウントが必要です。",
            "GITHUB 열기를 클릭하세요. 내용이 채워진 양식과 파일이 있는 폴더가 열립니다. GitHub 계정이 필요합니다." },
        ["Arraste o .zip para a caixa \"Report and log\" do formulário."] = new[] {
            "Drag the .zip into the form's \"Report and log\" box.",
            "Glissez le .zip dans la case « Report and log » du formulaire.",
            "Zieh die .zip in das Feld \"Report and log\" des Formulars.",
            "Arrastra el .zip a la casilla \"Report and log\" del formulario.",
            "Trascina lo .zip nella casella \"Report and log\" del modulo.",
            "フォームの「Report and log」欄に .zip をドラッグします。",
            "양식의 \"Report and log\" 칸에 .zip을 끌어다 놓으세요." },
        ["Confira, marque as caixas do fim e envie. A resposta chega pelo GitHub."] = new[] {
            "Check it, tick the boxes at the end and send. The answer comes through GitHub.",
            "Vérifiez, cochez les cases à la fin et envoyez. La réponse arrive par GitHub.",
            "Prüf alles, kreuz die Kästchen am Ende an und sende ab. Die Antwort kommt über GitHub.",
            "Revisa, marca las casillas del final y envía. La respuesta llega por GitHub.",
            "Controlla, spunta le caselle in fondo e invia. La risposta arriva su GitHub.",
            "内容を確認し、最後のチェックを入れて送信します。返事はGitHubに届きます。",
            "내용을 확인하고 맨 아래 항목에 체크한 뒤 보내세요. 답변은 GitHub로 옵니다." },
        ["MOSTRAR NA PASTA"] = new[] {
            "SHOW IN FOLDER",
            "AFFICHER DANS LE DOSSIER",
            "IM ORDNER ZEIGEN",
            "MOSTRAR EN LA CARPETA",
            "MOSTRA NELLA CARTELLA",
            "フォルダーで表示",
            "폴더에서 보기" },
        ["Registro"] = new[] {
            "Log",
            "Journal",
            "Protokoll",
            "Registro",
            "Log",
            "ログ",
            "로그" },
        ["Configurações"] = new[] {
            "Settings",
            "Réglages",
            "Einstellungen",
            "Ajustes",
            "Impostazioni",
            "設定",
            "설정" },
        ["Cartão de memória"] = new[] {
            "Memory card",
            "Carte mémoire",
            "Memory Card",
            "Tarjeta de memoria",
            "Memory card",
            "メモリーカード",
            "메모리 카드" },
        ["Escolha a jogatina"] = new[] {
            "Choose the session",
            "Choisissez la partie",
            "Sitzung auswählen",
            "Elige la sesión",
            "Scegli la sessione",
            "プレイを選ぶ",
            "플레이 선택" },
        ["Guarde o momento"] = new[] {
            "Keep the moment",
            "Gardez le moment",
            "Moment festhalten",
            "Guarda el momento",
            "Conserva il momento",
            "瞬間を残す",
            "순간 저장" },
        ["Arraste e envie"] = new[] {
            "Drag and send",
            "Glissez et envoyez",
            "Ziehen und senden",
            "Arrastra y envía",
            "Trascina e invia",
            "ドラッグして送信",
            "끌어다 놓고 보내기" },
        ["O launcher lista as suas últimas jogatinas com data, hora e lugar. A que deu problema costuma ser a primeira."] = new[] {
            "The launcher lists your latest sessions with date, time and place. The one with the problem is usually the first.",
            "Le launcher liste vos dernières parties avec la date, l'heure et le lieu. Celle qui pose problème est souvent la première.",
            "Der Launcher listet deine letzten Sitzungen mit Datum, Uhrzeit und Ort. Die mit dem Problem ist meist die erste.",
            "El launcher muestra tus últimas sesiones con fecha, hora y lugar. La del problema suele ser la primera.",
            "Il launcher elenca le ultime sessioni con data, ora e luogo. Quella con il problema di solito è la prima.",
            "最近のプレイが、日付・時刻・場所つきで並びます。問題が起きたのは、たいてい一番上です。",
            "최근 플레이가 날짜, 시간, 장소와 함께 나열됩니다. 문제가 생긴 것은 보통 맨 위입니다." },
        ["Na hora do problema, pause o jogo (Select) e escolha RELATAR PROBLEMA: o jogo guarda aquele instante sozinho. É opcional, mas ajuda muito."] = new[] {
            "When the problem shows, pause the game (Select) and choose REPORT A PROBLEM: the game keeps that moment by itself. Optional, but it helps a lot.",
            "Au moment du problème, mettez le jeu en pause (Select) et choisissez SIGNALER UN PROBLÈME : le jeu garde cet instant tout seul. Facultatif, mais très utile.",
            "Pausiere beim Problem das Spiel (Select) und wähle PROBLEM MELDEN: Das Spiel hält den Moment selbst fest. Optional, hilft aber sehr.",
            "Cuando ocurra, pausa el juego (Select) y elige INFORMAR DE UN PROBLEMA: el juego guarda ese instante solo. Es opcional, pero ayuda mucho.",
            "Al momento del problema, metti in pausa il gioco (Select) e scegli SEGNALA UN PROBLEMA: il gioco conserva quell'istante da solo. Facoltativo, ma aiuta molto.",
            "問題が起きたら、ゲームをポーズ（Select）して「問題を報告」を選びます。その瞬間が自動で保存されます。任意ですが、とても助かります。",
            "문제가 생기면 게임을 일시 정지(Select)하고 문제 신고를 선택하세요. 그 순간이 자동으로 저장됩니다. 선택 사항이지만 큰 도움이 됩니다." },
        ["O launcher junta tudo num .zip sem pastas nem nomes e abre o formulário do GitHub preenchido. Você só arrasta o arquivo e envia."] = new[] {
            "The launcher puts everything in a .zip, without folders or names, and opens the GitHub form filled in. You just drag the file and send.",
            "Le launcher réunit tout dans un .zip, sans dossiers ni noms, et ouvre le formulaire GitHub rempli. Il suffit de glisser le fichier et d'envoyer.",
            "Der Launcher packt alles in eine .zip, ohne Ordner und Namen, und öffnet das ausgefüllte GitHub-Formular. Du ziehst nur die Datei hinein und sendest.",
            "El launcher reúne todo en un .zip, sin carpetas ni nombres, y abre el formulario de GitHub rellenado. Solo arrastras el archivo y envías.",
            "Il launcher mette tutto in uno .zip, senza cartelle né nomi, e apre il modulo GitHub compilato. Devi solo trascinare il file e inviare.",
            "すべてを、フォルダーや名前を除いて .zip にまとめ、入力済みのGitHubフォームを開きます。あとはドラッグして送るだけです。",
            "폴더와 이름을 빼고 모두 .zip으로 묶은 뒤 내용이 채워진 GitHub 양식을 엽니다. 파일을 끌어다 놓고 보내기만 하면 됩니다." },
        ["Relatar um bug ficou fácil"] = new[] {
            "Reporting a bug is now easy",
            "Signaler un bug, c'est devenu facile",
            "Bugs melden ist jetzt einfach",
            "Informar de un error ahora es fácil",
            "Segnalare un bug ora è facile",
            "バグ報告が簡単になりました",
            "버그 신고가 쉬워졌습니다" },
        ["PRÓXIMO"] = new[] {
            "NEXT",
            "SUIVANT",
            "WEITER",
            "SIGUIENTE",
            "AVANTI",
            "次へ",
            "다음" },
        ["PULAR"] = new[] {
            "SKIP",
            "PASSER",
            "ÜBERSPRINGEN",
            "SALTAR",
            "SALTA",
            "スキップ",
            "건너뛰기" },
        ["FAZER UM RELATÓRIO"] = new[] {
            "MAKE A REPORT",
            "FAIRE UN RAPPORT",
            "BERICHT ERSTELLEN",
            "HACER UN INFORME",
            "FAI UN REPORT",
            "レポートを作る",
            "보고서 만들기" },
        ["CONCLUIR"] = new[] {
            "DONE",
            "TERMINER",
            "FERTIG",
            "TERMINAR",
            "FINE",
            "完了",
            "완료" },
        ["ABRIR O GITHUB"] = new[] {
            "OPEN GITHUB",
            "OUVRIR GITHUB",
            "GITHUB ÖFFNEN",
            "ABRIR GITHUB",
            "APRI GITHUB",
            "GITHUBを開く",
            "GITHUB 열기" },
        ["NOVIDADE"] = new[] {
            "NEW",
            "NOUVEAU",
            "NEU",
            "NOVEDAD",
            "NOVITÀ",
            "新機能",
            "새 기능" },
        ["O launcher monta tudo, com save state e registro."] = new[] {
            "The launcher puts it together, save state and log included.",
            "Le launcher prépare tout, sauvegarde d'état et journal compris.",
            "Der Launcher stellt alles zusammen, samt Speicherstand und Protokoll.",
            "El launcher lo prepara todo, con estado guardado y registro.",
            "Il launcher prepara tutto, con stato salvato e log.",
            "ステートセーブとログをまとめて用意します。",
            "상태 저장과 로그까지 한 번에 준비합니다." },
        ["VER COMO FUNCIONA"] = new[] {
            "SEE HOW IT WORKS",
            "VOIR COMMENT ÇA MARCHE",
            "SO GEHT'S ANSEHEN",
            "VER CÓMO FUNCIONA",
            "GUARDA COME FUNZIONA",
            "使い方を見る",
            "사용 방법 보기" },
        ["Cena do jogo"] = new[] {
            "Cutscene",
            "Cinématique",
            "Zwischenszene",
            "Escena",
            "Filmato",
            "ムービー",
            "컷신" },
        ["Título e menus"] = new[] {
            "Title and menus",
            "Titre et menus",
            "Titel und Menüs",
            "Título y menús",
            "Titolo e menu",
            "タイトル・メニュー",
            "타이틀 및 메뉴" },
        ["Local desconhecido"] = new[] {
            "Unknown place",
            "Lieu inconnu",
            "Unbekannter Ort",
            "Lugar desconocido",
            "Luogo sconosciuto",
            "場所不明",
            "알 수 없는 장소" },
        ["Junta os logs e, se quiser, um save state, e abre o formulário do GitHub já preenchido."] = new[] {
            "Puts together the logs and, if you want, a save state, and opens the GitHub form already filled in.",
            "Réunit les journaux et, si vous le voulez, une sauvegarde d'état, et ouvre le formulaire GitHub déjà rempli.",
            "Packt die Protokolle und auf Wunsch einen Speicherstand zusammen und öffnet das ausgefüllte GitHub-Formular.",
            "Reúne los registros y, si quieres, un estado guardado, y abre el formulario de GitHub ya rellenado.",
            "Raccoglie i log e, se vuoi, uno stato salvato, e apre il modulo GitHub già compilato.",
            "ログと、必要ならステートセーブをまとめ、入力済みのGitHubフォームを開きます。",
            "로그와 원하면 상태 저장까지 묶고 내용이 채워진 GitHub 양식을 엽니다." },
        // ---- the game's problem report (GameReport.cs)
        ["RELATAR PROBLEMA"] = new[] {
            "REPORT A PROBLEM",
            "SIGNALER UN PROBLÈME",
            "PROBLEM MELDEN",
            "INFORMAR DE UN PROBLEMA",
            "SEGNALA UN PROBLEMA",
            "問題を報告",
            "문제 신고" },
        ["Relatar um problema"] = new[] {
            "Report a problem",
            "Signaler un problème",
            "Ein Problem melden",
            "Informar de un problema",
            "Segnala un problema",
            "問題を報告",
            "문제 신고" },
        ["RELATÓRIO CRIADO"] = new[] {
            "REPORT CREATED",
            "RAPPORT CRÉÉ",
            "BERICHT ERSTELLT",
            "INFORME CREADO",
            "REPORT CREATO",
            "レポートを作成しました",
            "보고서 생성됨" },
        ["CRIAR RELATÓRIO"] = new[] {
            "CREATE REPORT",
            "CRÉER LE RAPPORT",
            "BERICHT ERSTELLEN",
            "CREAR INFORME",
            "CREA REPORT",
            "レポートを作成",
            "보고서 만들기" },
        ["AGORA NÃO"] = new[] {
            "NOT NOW",
            "PAS MAINTENANT",
            "JETZT NICHT",
            "AHORA NO",
            "NON ORA",
            "今はしない",
            "나중에" },
        ["Incluir meus saves do cartão de memória"] = new[] {
            "Include my memory card saves",
            "Inclure mes sauvegardes de carte mémoire",
            "Meine Memory-Card-Spielstände beilegen",
            "Incluir mis partidas de la tarjeta de memoria",
            "Includi i miei salvataggi della memory card",
            "メモリーカードのセーブを含める",
            "메모리 카드 세이브 포함" },
        // ---- uninstaller (Uninstall.cs) and playing without the launcher (MGSTT.exe --play)
        ["Desinstalar"] = new[] { "Uninstall", "Désinstaller", "Deinstallieren", "Desinstalar", "Disinstalla",
                                  "アンインストール", "제거" },
        ["ENCERRAR OPERAÇÃO"] = new[] { "END OPERATION", "FIN DE L'OPÉRATION", "EINSATZ BEENDEN", "TERMINAR OPERACIÓN",
                                        "CHIUDI OPERAZIONE", "作戦終了", "작전 종료" },
        ["CONFIRMAR"] = new[] { "CONFIRM", "CONFIRMER", "BESTÄTIGEN", "CONFIRMAR", "CONFERMA", "確認", "확인" },
        ["REMOÇÃO"] = new[] { "REMOVAL", "SUPPRESSION", "ENTFERNEN", "ELIMINACIÓN", "RIMOZIONE", "削除", "삭제" },
        ["CONCLUÍDO"] = new[] { "DONE", "TERMINÉ", "FERTIG", "LISTO", "FATTO", "完了", "완료" },
        ["DESINSTALAR O JOGO"] =
            new[] { "UNINSTALL THE GAME", "DÉSINSTALLER LE JEU", "SPIEL DEINSTALLIEREN", "DESINSTALAR EL JUEGO",
                    "DISINSTALLA IL GIOCO", "ゲームをアンインストール", "게임 제거" },
        ["A pasta do jogo é apagada por inteiro:"] =
            new[] { "The game's folder is deleted entirely:", "Le dossier du jeu est supprimé entièrement :",
                    "Der Ordner des Spiels wird vollständig gelöscht:", "La carpeta del juego se borra por completo:",
                    "La cartella del gioco viene eliminata per intero:", "ゲームのフォルダーを丸ごと削除します：",
                    "게임 폴더 전체가 삭제됩니다:" },
        ["Edição {0}  ·  {1:0.0} GB"] =
            new[] { "Edition {0}  ·  {1:0.0} GB", "Édition {0}  ·  {1:0.0} Go", "Edition {0}  ·  {1:0.0} GB",
                    "Edición {0}  ·  {1:0.0} GB", "Edizione {0}  ·  {1:0.0} GB", "エディション {0}  ·  {1:0.0} GB",
                    "에디션 {0}  ·  {1:0.0} GB" },
        [
            "Saem também os atalhos da Área de Trabalho e a entrada em Aplicativos instalados. As imagens dos seus discos (ISOs) ficam onde estão."
        ] = new
        [] { "The desktop shortcuts and the entry in Installed apps go too. Your disc images (ISOs) stay where they are.",
             "Les raccourcis du Bureau et l'entrée dans Applications installées partent aussi. Vos images de disque (ISO) restent où elles sont.",
             "Die Desktop-Verknüpfungen und der Eintrag unter Installierte Apps werden auch entfernt. Deine Disc-Images (ISOs) bleiben, wo sie sind.",
             "También se van los accesos directos del Escritorio y la entrada en Aplicaciones instaladas. Tus imágenes de disco (ISO) se quedan donde están.",
             "Vanno via anche i collegamenti sul Desktop e la voce in App installate. Le tue immagini disco (ISO) restano dove sono.",
             "デスクトップのショートカットと「インストールされているアプリ」の項目も削除します。ディスクイメージ（ISO）はそのまま残ります。",
             "바탕 화면 바로 가기와 설치된 앱 항목도 함께 지워집니다. 디스크 이미지(ISO)는 그대로 남습니다." },
        ["Guardar os saves em Documentos"] =
            new[] { "Keep the saves in Documents", "Garder les sauvegardes dans Documents",
                    "Spielstände in Dokumente behalten", "Guardar las partidas en Documentos",
                    "Conserva i salvataggi in Documenti", "セーブデータをドキュメントに残す",
                    "세이브를 문서 폴더에 보관" },
        ["DESINSTALAR"] = new[] { "UNINSTALL", "DÉSINSTALLER", "DEINSTALLIEREN", "DESINSTALAR", "DISINSTALLA",
                                  "アンインストール", "제거" },
        ["Apagando os arquivos do jogo…"] =
            new[] { "Deleting the game's files…", "Suppression des fichiers du jeu…", "Spieldateien werden gelöscht…",
                    "Borrando los archivos del juego…", "Eliminazione dei file del gioco…", "ゲームのファイルを削除中…",
                    "게임 파일을 삭제하는 중…" },
        ["{0:0}%   ·   {1} / {2} arquivos"] =
            new[] { "{0:0}%   ·   {1} / {2} files", "{0:0} %   ·   {1} / {2} fichiers",
                    "{0:0} %   ·   {1} / {2} Dateien", "{0:0}%   ·   {1} / {2} archivos", "{0:0}%   ·   {1} / {2} file",
                    "{0:0}%   ·   {1} / {2} ファイル", "{0:0}%   ·   파일 {1} / {2}" },
        ["Só a pasta do jogo é apagada. Nada fora dela é alterado."] =
            new[] { "Only the game's folder is deleted. Nothing outside it is changed.",
                    "Seul le dossier du jeu est supprimé. Rien en dehors n'est modifié.",
                    "Nur der Ordner des Spiels wird gelöscht. Nichts außerhalb wird verändert.",
                    "Solo se borra la carpeta del juego. Nada fuera de ella se modifica.",
                    "Viene eliminata solo la cartella del gioco. Nulla al di fuori viene modificato.",
                    "削除するのはゲームのフォルダーだけです。それ以外は変更しません。",
                    "게임 폴더만 삭제됩니다. 그 밖의 것은 바뀌지 않습니다." },
        ["JOGO DESINSTALADO"] =
            new[] { "GAME UNINSTALLED", "JEU DÉSINSTALLÉ", "SPIEL DEINSTALLIERT", "JUEGO DESINSTALADO",
                    "GIOCO DISINSTALLATO", "アンインストール完了", "게임 제거 완료" },
        ["DESINSTALAÇÃO INCOMPLETA"] =
            new[] { "UNINSTALL INCOMPLETE", "DÉSINSTALLATION INCOMPLÈTE", "DEINSTALLATION UNVOLLSTÄNDIG",
                    "DESINSTALACIÓN INCOMPLETA", "DISINSTALLAZIONE INCOMPLETA", "アンインストール未完了",
                    "제거가 완료되지 않음" },
        ["Seus saves foram guardados em:"] =
            new[] { "Your saves were kept in:", "Vos sauvegardes ont été gardées dans :",
                    "Deine Spielstände wurden hier gesichert:", "Tus partidas se guardaron en:",
                    "I tuoi salvataggi sono stati conservati in:", "セーブデータの保存先：", "세이브가 보관된 곳:" },
        ["ABRIR OS SAVES"] = new[] { "OPEN THE SAVES", "OUVRIR LES SAUVEGARDES", "SPIELSTÄNDE ÖFFNEN",
                                     "ABRIR LAS PARTIDAS", "APRI I SALVATAGGI", "セーブデータを開く", "세이브 열기" },
        ["Obrigado por jogar."] = new[] { "Thank you for playing.", "Merci d'avoir joué.", "Danke fürs Spielen.",
                                          "Gracias por jugar.", "Grazie per aver giocato.",
                                          "プレイしていただきありがとうございました。", "플레이해 주셔서 감사합니다." },
        ["Jogo desinstalado."] =
            new[] { "Game uninstalled.", "Jeu désinstallé.", "Spiel deinstalliert.", "Juego desinstalado.",
                    "Gioco disinstallato.", "ゲームをアンインストールしました。", "게임을 제거했습니다." },
        ["Alguns arquivos estavam em uso e ficaram na pasta: apague-a à mão."] =
            new[] { "Some files were in use and stayed in the folder: delete it by hand.",
                    "Certains fichiers étaient utilisés et sont restés dans le dossier : supprimez-le à la main.",
                    "Einige Dateien waren in Benutzung und blieben im Ordner: Lösche ihn von Hand.",
                    "Algunos archivos estaban en uso y quedaron en la carpeta: bórrala a mano.",
                    "Alcuni file erano in uso e sono rimasti nella cartella: eliminala a mano.",
                    "使用中のファイルがフォルダーに残りました。手動で削除してください。",
                    "사용 중이던 파일이 폴더에 남았습니다. 직접 지워 주세요." },
        ["Feche o jogo antes de desinstalar."] =
            new[] { "Close the game before uninstalling.", "Fermez le jeu avant de désinstaller.",
                    "Schließe das Spiel vor dem Deinstallieren.", "Cierra el juego antes de desinstalar.",
                    "Chiudi il gioco prima di disinstallare.", "アンインストールの前にゲームを閉じてください。",
                    "제거하기 전에 게임을 닫으세요." },
        ["MGSTT 2.1: jogar direto, sem o launcher"] =
            new[] { "MGSTT 2.1: play straight away, without the launcher",
                    "MGSTT 2.1 : jouer directement, sans le launcher", "MGSTT 2.1: direkt spielen, ohne Launcher",
                    "MGSTT 2.1: jugar directo, sin el launcher", "MGSTT 2.1: gioca subito, senza il launcher",
                    "MGSTT 2.1：ランチャーなしですぐにプレイ", "MGSTT 2.1: 런처 없이 바로 플레이" },
        ["ATALHO: JOGAR DIRETO"] =
            new[] { "SHORTCUT: PLAY DIRECTLY", "RACCOURCI : JOUER DIRECT", "VERKNÜPFUNG: DIREKT SPIELEN",
                    "ACCESO: JUGAR DIRECTO", "COLLEGAMENTO: GIOCA SUBITO", "ショートカット：直接プレイ",
                    "바로 가기: 바로 플레이" },
        ["ATALHO CRIADO NA ÁREA DE TRABALHO"] =
            new[] { "SHORTCUT CREATED ON THE DESKTOP", "RACCOURCI CRÉÉ SUR LE BUREAU",
                    "VERKNÜPFUNG AUF DEM DESKTOP ERSTELLT", "ACCESO DIRECTO CREADO EN EL ESCRITORIO",
                    "COLLEGAMENTO CREATO SUL DESKTOP", "デスクトップにショートカットを作成しました",
                    "바탕 화면에 바로 가기를 만들었습니다" },
        ["Cria na Área de Trabalho um atalho que abre o jogo sem o launcher, com as escolhas daqui."] = new
        [] { "Creates a desktop shortcut that opens the game without the launcher, with the choices made here.",
             "Crée sur le Bureau un raccourci qui ouvre le jeu sans le launcher, avec les choix faits ici.",
             "Erstellt auf dem Desktop eine Verknüpfung, die das Spiel ohne Launcher öffnet, mit den Einstellungen von hier.",
             "Crea en el Escritorio un acceso directo que abre el juego sin el launcher, con lo que elegiste aquí.",
             "Crea sul Desktop un collegamento che apre il gioco senza il launcher, con le scelte fatte qui.",
             "ランチャーなしでゲームを開くショートカットをデスクトップに作ります（ここでの設定を使います）。",
             "런처 없이 게임을 여는 바로 가기를 바탕 화면에 만듭니다(여기서 고른 설정 사용)." },
        ["Remove o jogo deste computador (os saves podem ser guardados)."] =
            new[] { "Removes the game from this computer (the saves can be kept).",
                    "Supprime le jeu de cet ordinateur (les sauvegardes peuvent être gardées).",
                    "Entfernt das Spiel von diesem Computer (Spielstände können behalten werden).",
                    "Quita el juego de este equipo (las partidas se pueden guardar).",
                    "Rimuove il gioco da questo computer (i salvataggi si possono conservare).",
                    "このPCからゲームを削除します（セーブデータは残せます）。",
                    "이 컴퓨터에서 게임을 제거합니다(세이브는 보관할 수 있습니다)." },
        // ---- launcher
        ["SAIR"] = new[] { "EXIT", "QUITTER", "BEENDEN", "SALIR", "ESCI", "終了", "종료" },
        ["VOLTAR"] = new[] { "BACK", "RETOUR", "ZURÜCK", "VOLVER", "INDIETRO", "戻る", "뒤로" },
        ["GRÁFICOS"] = new[] { "GRAPHICS", "GRAPHISMES", "GRAFIK", "GRÁFICOS", "GRAFICA", "グラフィック", "그래픽" },
        ["SOM"] = new[] { "SOUND", "SON", "TON", "SONIDO", "AUDIO", "サウンド", "사운드" },
        ["ANIMAÇÕES"] = new[] { "ANIMATIONS", "ANIMATIONS", "ANIMATIONEN", "ANIMACIONES", "ANIMAZIONI",
                                "アニメーション", "애니메이션" },
        ["SOM ATIVADO"] = new[] { "SOUND ON", "SON ACTIVÉ", "TON AN", "SONIDO ACTIVADO", "AUDIO ATTIVO",
                                  "サウンド オン", "사운드 켜짐" },
        ["SOM DESATIVADO"] = new[] { "SOUND OFF", "SON DÉSACTIVÉ", "TON AUS", "SONIDO DESACTIVADO", "AUDIO DISATTIVATO",
                                     "サウンド オフ", "사운드 꺼짐" },
        ["MOVIMENTO REDUZIDO"] = new[] { "REDUCED MOTION", "MOUVEMENT RÉDUIT", "WENIGER BEWEGUNG",
                                         "MOVIMIENTO REDUCIDO", "MOVIMENTO RIDOTTO", "動きを減らす", "움직임 줄이기" },
        ["ANIMAÇÕES SUAVES"] =
            new[] { "SMOOTH ANIMATIONS", "ANIMATIONS FLUIDES", "FLÜSSIGE ANIMATIONEN", "ANIMACIONES SUAVES",
                    "ANIMAZIONI FLUIDE", "なめらかなアニメーション", "부드러운 애니메이션" },
        ["JOGAR"] = new[] { "PLAY", "JOUER", "SPIELEN", "JUGAR", "GIOCA", "プレイ", "플레이" },
        ["Jogar"] = new[] { "Play", "Jouer", "Spielen", "Jugar", "Gioca", "プレイ", "플레이" },
        ["ABRIR PASTA"] = new[] { "OPEN FOLDER", "OUVRIR LE DOSSIER", "ORDNER ÖFFNEN", "ABRIR CARPETA", "APRI CARTELLA",
                                  "フォルダーを開く", "폴더 열기" },
        ["ATUALIZAR"] =
            new[] { "UPDATE", "METTRE À JOUR", "AKTUALISIEREN", "ACTUALIZAR", "AGGIORNA", "アップデート", "업데이트" },
        ["MANUAL"] = new[] { "MANUAL", "MANUEL", "ANLEITUNG", "MANUAL", "MANUALE", "説明書", "설명서" },
        ["CAPA"] = new[] { "COVER", "JAQUETTE", "COVER", "PORTADA", "COPERTINA", "ジャケット", "표지" },
        ["Ativar ou silenciar som do launcher"] =
            new[] { "Turn the launcher's sound on or off", "Activer ou couper le son du launcher",
                    "Launcher-Ton an/aus", "Activar o silenciar el sonido del launcher",
                    "Attiva o disattiva l'audio del launcher", "ランチャーの音のオン/オフ", "런처 소리 켜기/끄기" },
        ["Clique para alternar a opção"] =
            new[] { "Click to change the option", "Cliquez pour changer l'option", "Klicken, um die Option zu ändern",
                    "Haz clic para cambiar la opción", "Clicca per cambiare l'opzione", "クリックで切り替え",
                    "클릭하여 변경" },
        ["ATUALIZANDO…"] = new[] { "UPDATING…", "MISE À JOUR…", "AKTUALISIERE…", "ACTUALIZANDO…", "AGGIORNAMENTO…",
                                   "アップデート中…", "업데이트 중…" },
        ["ATUALIZAR PARA {0}"] =
            new[] { "UPDATE TO {0}", "METTRE À JOUR VERS {0}", "AUF {0} AKTUALISIEREN", "ACTUALIZAR A {0}",
                    "AGGIORNA A {0}", "{0} にアップデート", "{0}(으)로 업데이트" },
        ["PRÉVIA VISUAL  /  INICIALIZAÇÃO DESABILITADA"] =
            new[] { "VISUAL PREVIEW  /  LAUNCH DISABLED", "APERÇU VISUEL  /  LANCEMENT DÉSACTIVÉ",
                    "VORSCHAU  /  START DEAKTIVIERT", "VISTA PREVIA  /  INICIO DESACTIVADO",
                    "ANTEPRIMA  /  AVVIO DISATTIVATO", "プレビュー  /  起動は無効", "미리보기  /  실행 비활성화" },
        ["INSTALAÇÃO LOCAL"] =
            new[] { "LOCAL INSTALLATION", "INSTALLATION LOCALE", "LOKALE INSTALLATION", "INSTALACIÓN LOCAL",
                    "INSTALLAZIONE LOCALE", "ローカル インストール", "로컬 설치" },
        ["ATUALIZAÇÃO {0} DISPONÍVEL"] =
            new[] { "UPDATE {0} AVAILABLE", "MISE À JOUR {0} DISPONIBLE", "UPDATE {0} VERFÜGBAR",
                    "ACTUALIZACIÓN {0} DISPONIBLE", "AGGIORNAMENTO {0} DISPONIBILE", "アップデート {0} があります",
                    "업데이트 {0} 사용 가능" },
        ["FECHE O JOGO ANTES DE ATUALIZAR"] =
            new[] { "CLOSE THE GAME BEFORE UPDATING", "FERMEZ LE JEU AVANT LA MISE À JOUR",
                    "SPIEL VOR DEM UPDATE SCHLIESSEN", "CIERRA EL JUEGO ANTES DE ACTUALIZAR",
                    "CHIUDI IL GIOCO PRIMA DI AGGIORNARE", "アップデート前にゲームを閉じてください",
                    "업데이트 전에 게임을 닫으세요" },
        ["ATUALIZADO PARA {0}: REINICIANDO"] =
            new[] { "UPDATED TO {0}: RESTARTING", "MIS À JOUR VERS {0} : REDÉMARRAGE", "AUF {0} AKTUALISIERT: NEUSTART",
                    "ACTUALIZADO A {0}: REINICIANDO", "AGGIORNATO A {0}: RIAVVIO", "{0} に更新しました: 再起動中",
                    "{0}(으)로 업데이트됨: 다시 시작 중" },
        ["JOGO ENCERRADO"] = new[] { "GAME CLOSED", "JEU FERMÉ", "SPIEL BEENDET", "JUEGO CERRADO", "GIOCO CHIUSO",
                                     "ゲーム終了", "게임 종료됨" },
        ["OPERAÇÃO INICIADA"] = new[] { "OPERATION STARTED", "OPÉRATION LANCÉE", "OPERATION GESTARTET",
                                        "OPERACIÓN INICIADA", "OPERAZIONE AVVIATA", "作戦開始", "작전 개시" },
        ["AJUSTES"] = new[] { "LAUNCHER", "RÉGLAGES", "LAUNCHER-", "AJUSTES", "IMPOSTAZIONI", "ランチャー", "런처" },
        ["DO LAUNCHER"] =
            new[] { "SETTINGS", "DU LAUNCHER", "EINSTELLUNGEN", "DEL LAUNCHER", "DEL LAUNCHER", "設定", "설정" },
        ["CENTRAL"] = new[] { "OPERATIONS", "CENTRE", "EINSATZ-", "CENTRAL", "CENTRALE", "作戦", "작전" },
        ["DE OPERAÇÕES"] =
            new[] { "CENTER", "D'OPÉRATIONS", "ZENTRALE", "DE OPERACIONES", "OPERATIVA", "司令室", "사령실" },
        ["STATUS DO SISTEMA"] = new[] { "SYSTEM STATUS", "ÉTAT DU SYSTÈME", "SYSTEMSTATUS", "ESTADO DEL SISTEMA",
                                        "STATO DEL SISTEMA", "システム状態", "시스템 상태" },
        ["PRONTO PARA JOGAR"] = new[] { "READY TO PLAY", "PRÊT À JOUER", "BEREIT ZUM SPIELEN", "LISTO PARA JUGAR",
                                        "PRONTO A GIOCARE", "プレイ準備完了", "플레이 준비 완료" },
        ["VERIFICANDO ATUALIZAÇÕES"] =
            new[] { "CHECKING FOR UPDATES", "RECHERCHE DE MISES À JOUR", "SUCHE NACH UPDATES",
                    "BUSCANDO ACTUALIZACIONES", "RICERCA AGGIORNAMENTI", "アップデートを確認中", "업데이트 확인 중" },
        ["ATUALIZAÇÃO {0}"] = new[] { "UPDATE {0}", "MISE À JOUR {0}", "UPDATE {0}", "ACTUALIZACIÓN {0}",
                                      "AGGIORNAMENTO {0}", "アップデート {0}", "업데이트 {0}" },
        ["ATUALIZANDO"] = new[] { "UPDATING", "MISE À JOUR", "AKTUALISIERE", "ACTUALIZANDO", "AGGIORNAMENTO",
                                  "アップデート中", "업데이트 중" },
        ["JOGO EM EXECUÇÃO"] = new[] { "GAME RUNNING", "JEU EN COURS", "SPIEL LÄUFT", "JUEGO EN CURSO",
                                       "GIOCO IN CORSO", "ゲーム実行中", "게임 실행 중" },
        ["MODO PRÉVIA"] = new[] { "PREVIEW MODE", "MODE APERÇU", "VORSCHAUMODUS", "MODO VISTA PREVIA",
                                  "MODALITÀ ANTEPRIMA", "プレビューモード", "미리보기 모드" },
        ["NÃO INSTALADO"] = new[] { "NOT INSTALLED", "NON INSTALLÉ", "NICHT INSTALLIERT", "NO INSTALADO",
                                    "NON INSTALLATO", "未インストール", "설치되지 않음" },
        ["EDIÇÃO"] = new[] { "EDITION", "ÉDITION", "EDITION", "EDICIÓN", "EDIZIONE", "エディション", "에디션" },
        ["Nenhuma instalação validada nesta prévia."] =
            new[] { "No validated installation in this preview.", "Aucune installation validée dans cet aperçu.",
                    "Keine geprüfte Installation in dieser Vorschau.",
                    "Ninguna instalación validada en esta vista previa.",
                    "Nessuna installazione verificata in questa anteprima.",
                    "このプレビューには確認済みのインストールがありません。",
                    "이 미리보기에는 확인된 설치가 없습니다." },
        ["Discos e perfil vinculados à instalação local."] =
            new[] { "Discs and profile tied to this installation.", "Disques et profil liés à cette installation.",
                    "Discs und Profil gehören zu dieser Installation.",
                    "Discos y perfil vinculados a esta instalación.", "Dischi e profilo legati a questa installazione.",
                    "ディスクとプロファイルはこのインストール専用です。",
                    "디스크와 프로필이 이 설치에 연결되어 있습니다." },
        ["RENDERIZADOR"] =
            new[] { "RENDERER", "RENDU", "RENDERER", "RENDERIZADOR", "RENDERER", "レンダラー", "렌더러" },
        ["INICIALIZAÇÃO BLOQUEADA"] = new[] { "LAUNCH LOCKED", "LANCEMENT BLOQUÉ", "START GESPERRT", "INICIO BLOQUEADO",
                                              "AVVIO BLOCCATO", "起動ロック中", "실행 잠김" },
        ["PRONTO PARA INICIAR"] = new[] { "READY TO START", "PRÊT À DÉMARRER", "STARTBEREIT", "LISTO PARA INICIAR",
                                          "PRONTO ALL'AVVIO", "起動準備完了", "시작 준비 완료" },
        ["Disponível após validação da instalação."] =
            new[] { "Available once the installation is validated.", "Disponible après validation de l'installation.",
                    "Verfügbar nach Prüfung der Installation.", "Disponible tras validar la instalación.",
                    "Disponibile dopo la verifica dell'installazione.", "インストール確認後に利用できます。",
                    "설치 확인 후 사용할 수 있습니다." },
        ["Use o botão Play ao lado da capa."] =
            new[] { "Use the Play button next to the cover.", "Utilisez le bouton Play à côté de la jaquette.",
                    "Nutze die Play-Taste neben dem Cover.", "Usa el botón Play junto a la portada.",
                    "Usa il pulsante Play accanto alla copertina.", "ジャケット横の再生ボタンで開始します。",
                    "표지 옆의 재생 버튼을 누르세요." },
        ["Aplicados ao iniciar. O preset vale para o jogo inteiro, como no menu."] =
            new[] { "Applied at launch. A preset covers the whole game, as in the menu.",
                    "Appliqués au lancement. Le préréglage vaut pour tout le jeu, comme dans le menu.",
                    "Beim Start übernommen. Ein Preset gilt für das ganze Spiel, wie im Menü.",
                    "Se aplican al iniciar. El preset vale para todo el juego, como en el menú.",
                    "Applicate all'avvio. Il preset vale per tutto il gioco, come nel menu.",
                    "起動時に適用。プリセットはメニューと同じくゲーム全体に適用されます。",
                    "실행 시 적용됩니다. 프리셋은 메뉴처럼 게임 전체에 적용됩니다." },
        ["MSAA 2x: o dobro de pixels, sem MSAA. 8x: 4x MSAA + o dobro de pixels (beta)."] =
            new[] { "MSAA 2x: twice the pixels, no MSAA. 8x: 4x MSAA + twice the pixels (beta).",
                    "MSAA 2x : deux fois plus de pixels, sans MSAA. 8x : 4x MSAA + deux fois plus de pixels (bêta).",
                    "MSAA 2x: doppelte Pixel, ohne MSAA. 8x: 4x MSAA + doppelte Pixel (Beta).",
                    "MSAA 2x: el doble de píxeles, sin MSAA. 8x: 4x MSAA + el doble de píxeles (beta).",
                    "MSAA 2x: il doppio dei pixel, senza MSAA. 8x: 4x MSAA + il doppio dei pixel (beta).",
                    "MSAA 2x: 2倍のピクセル（MSAAなし）。8x: 4x MSAA + 2倍のピクセル（ベータ）。",
                    "MSAA 2x: 픽셀 2배, MSAA 없음. 8x: 4x MSAA + 픽셀 2배 (베타)." },
        ["ARQUIVOS"] = new[] { "FILES", "FICHIERS", "DATEIEN", "ARCHIVOS", "FILE", "ファイル", "파일" },
        ["01   Discos da edição"] =
            new[] { "01   The edition's discs", "01   Disques de l'édition", "01   Discs der Edition",
                    "01   Discos de la edición", "01   Dischi dell'edizione", "01   エディションのディスク",
                    "01   에디션 디스크" },
        ["02   Perfil e saves isolados"] =
            new[] { "02   Separate profile and saves", "02   Profil et sauvegardes séparés",
                    "02   Eigenes Profil und Spielstände", "02   Perfil y partidas aparte",
                    "02   Profilo e salvataggi separati", "02   独立したプロファイルとセーブ",
                    "02   독립된 프로필과 세이브" },
        ["03   Recursos locais"] =
            new[] { "03   Local resources", "03   Ressources locales", "03   Lokale Ressourcen",
                    "03   Recursos locales", "03   Risorse locali", "03   ローカルリソース", "03   로컬 리소스" },
        ["Disponível após instalação validada."] =
            new[] { "Available after a validated installation.", "Disponible après une installation validée.",
                    "Verfügbar nach geprüfter Installation.", "Disponible tras una instalación validada.",
                    "Disponibile dopo un'installazione verificata.", "確認済みインストール後に利用できます。",
                    "확인된 설치 후 사용할 수 있습니다." },
        ["Pasta independente da instalação."] =
            new[] { "A folder of this installation alone.", "Un dossier propre à cette installation.",
                    "Ein eigener Ordner dieser Installation.", "Una carpeta propia de esta instalación.",
                    "Una cartella propria di questa installazione.", "このインストール専用のフォルダーです。",
                    "이 설치 전용 폴더입니다." },
        ["CAPA / MANUAL"] = new[] { "COVER / MANUAL", "JAQUETTE / MANUEL", "COVER / ANLEITUNG", "PORTADA / MANUAL",
                                    "COPERTINA / MANUALE", "ジャケット / 説明書", "표지 / 설명서" },
        ["O idioma vale para o launcher e para o jogo. A região vem dos seus discos."] =
            new[] { "The language applies to the launcher and the game. The region comes from your discs.",
                    "La langue s'applique au launcher et au jeu. La région vient de vos disques.",
                    "Die Sprache gilt für Launcher und Spiel. Die Region kommt von deinen Discs.",
                    "El idioma vale para el launcher y el juego. La región viene de tus discos.",
                    "La lingua vale per il launcher e il gioco. La regione viene dai tuoi dischi.",
                    "言語はランチャーとゲームに適用されます。地域はお使いのディスクで決まります。",
                    "언어는 런처와 게임에 적용됩니다. 지역은 디스크에 따라 정해집니다." },
        ["SOM DO LAUNCHER"] = new[] { "LAUNCHER SOUND", "SON DU LAUNCHER", "LAUNCHER-TON", "SONIDO DEL LAUNCHER",
                                      "AUDIO DEL LAUNCHER", "ランチャーのサウンド", "런처 사운드" },
        ["Ativa os sons locais de navegação e seleção."] =
            new[] { "Turns on the navigation and selection sounds.", "Active les sons de navigation et de sélection.",
                    "Schaltet Navigations- und Auswahltöne ein.", "Activa los sonidos de navegación y selección.",
                    "Attiva i suoni di navigazione e selezione.", "ナビゲーションと選択の効果音をオンにします。",
                    "탐색 및 선택 효과음을 켭니다." },
        ["O volume do jogo permanece independente."] =
            new[] { "The game's volume stays separate.", "Le volume du jeu reste indépendant.",
                    "Die Spiellautstärke bleibt unabhängig.", "El volumen del juego es independiente.",
                    "Il volume del gioco resta separato.", "ゲームの音量は別に設定されます。",
                    "게임 볼륨은 별도로 유지됩니다." },
        ["Controle das transições e efeitos da interface."] =
            new[] { "Control of the interface's transitions and effects.",
                    "Contrôle des transitions et effets de l'interface.", "Steuerung der Übergänge und Effekte.",
                    "Control de las transiciones y efectos.", "Controllo di transizioni ed effetti.",
                    "画面切り替えとエフェクトの設定です。", "화면 전환과 효과를 설정합니다." },
        ["Reduza o movimento para uma interface estática."] =
            new[] { "Reduce motion for a still interface.", "Réduisez le mouvement pour une interface fixe.",
                    "Weniger Bewegung für eine ruhige Oberfläche.", "Reduce el movimiento para una interfaz estática.",
                    "Riduci il movimento per un'interfaccia statica.", "動きを減らして静止した画面にします。",
                    "움직임을 줄여 정적인 화면으로 만듭니다." },
        ["Projeto de fãs, não oficial."] =
            new[] { "Fan project, unofficial.", "Projet de fans, non officiel.", "Fanprojekt, inoffiziell.",
                    "Proyecto de fans, no oficial.", "Progetto di fan, non ufficiale.",
                    "非公式のファンプロジェクトです。", "비공식 팬 프로젝트입니다." },
        ["Marcas e artes de seus respectivos titulares."] =
            new[] { "Trademarks and art belong to their owners.", "Marques et illustrations à leurs détenteurs.",
                    "Marken und Artwork gehören ihren Inhabern.", "Marcas y arte de sus respectivos titulares.",
                    "Marchi e immagini dei rispettivi titolari.", "商標とアートは各権利者に帰属します。",
                    "상표와 아트는 각 권리자에게 있습니다." },
        ["Atribuições e licenças acompanham o pacote."] =
            new[] { "Credits and licenses ship with the package.", "Crédits et licences sont fournis avec le paquet.",
                    "Credits und Lizenzen liegen dem Paket bei.", "Créditos y licencias acompañan al paquete.",
                    "Crediti e licenze sono inclusi nel pacchetto.", "クレジットとライセンスは同梱されています。",
                    "크레딧과 라이선스가 함께 제공됩니다." },
        ["PRESET GRÁFICO"] = new[] { "GRAPHICS PRESET", "PRÉRÉGLAGE GRAPHIQUE", "GRAFIK-PRESET", "PRESET GRÁFICO",
                                     "PRESET GRAFICO", "グラフィックプリセット", "그래픽 프리셋" },
        ["RESOLUÇÃO INTERNA"] = new[] { "INTERNAL RESOLUTION", "RÉSOLUTION INTERNE", "INTERNE AUFLÖSUNG",
                                        "RESOLUCIÓN INTERNA", "RISOLUZIONE INTERNA", "内部解像度", "내부 해상도" },
        ["ANISOTRÓPICO"] =
            new[] { "ANISOTROPIC", "ANISOTROPE", "ANISOTROP", "ANISOTRÓPICO", "ANISOTROPICO", "異方性", "이방성" },
        ["QUADROS"] =
            new[] { "FRAME RATE", "IMAGES/S", "BILDRATE", "FOTOGRAMAS", "FOTOGRAMMI", "フレームレート", "프레임" },
        ["JANELA DO JOGO"] = new[] { "GAME WINDOW", "FENÊTRE DU JEU", "SPIELFENSTER", "VENTANA DEL JUEGO",
                                     "FINESTRA DEL GIOCO", "ゲームウィンドウ", "게임 창" },
        ["SHADERS ANTECIPADOS"] =
            new[] { "PRECOMPILED SHADERS", "SHADERS ANTICIPÉS", "VORAB-SHADER", "SHADERS ANTICIPADOS",
                    "SHADER ANTICIPATI", "シェーダー事前準備", "셰이더 사전 컴파일" },
        ["TEXTURAS HD / CACHE"] =
            new[] { "HD TEXTURES / CACHE", "TEXTURES HD / CACHE", "HD-TEXTUREN / CACHE", "TEXTURAS HD / CACHÉ",
                    "TEXTURE HD / CACHE", "HDテクスチャ / キャッシュ", "HD 텍스처 / 캐시" },
        ["PROPORÇÃO"] = new[] { "ASPECT RATIO", "FORMAT", "SEITENVERHÄLTNIS", "PROPORCIÓN", "PROPORZIONI",
                                "アスペクト比", "화면 비율" },
        ["JANELA"] = new[] { "WINDOW", "FENÊTRE", "FENSTER", "VENTANA", "FINESTRA", "ウィンドウ", "창" },
        ["NATIVO / 30"] = new[] { "NATIVE / 30", "NATIF / 30", "NATIV / 30", "NATIVO / 30", "NATIVO / 30",
                                  "ネイティブ / 30", "네이티브 / 30" },
        ["TELA CHEIA"] = new[] { "FULLSCREEN", "PLEIN ÉCRAN", "VOLLBILD", "PANTALLA COMPLETA", "SCHERMO INTERO",
                                 "フルスクリーン", "전체 화면" },
        ["Vale para o launcher e para o jogo. Dá para trocar depois em Configurações."] =
            new[] { "Applies to the launcher and the game. You can change it later in Settings.",
                    "S'applique au launcher et au jeu. Modifiable ensuite dans les Paramètres.",
                    "Gilt für Launcher und Spiel. Später in den Einstellungen änderbar.",
                    "Vale para el launcher y el juego. Puedes cambiarlo luego en Ajustes.",
                    "Vale per il launcher e il gioco. Puoi cambiarla poi nelle Impostazioni.",
                    "ランチャーとゲームに適用されます。後から設定で変更できます。",
                    "런처와 게임에 적용됩니다. 나중에 설정에서 바꿀 수 있습니다." },

        ["VERIFICAR"] = new[] { "CHECK", "VÉRIFIER", "PRÜFEN", "BUSCAR", "VERIFICA", "確認", "확인" },
        ["NENHUMA ATUALIZAÇÃO NOVA"] = new[] { "NO NEW UPDATE", "AUCUNE NOUVELLE MISE À JOUR", "KEIN NEUES UPDATE",
                                               "NO HAY ACTUALIZACIONES NUEVAS", "NESSUN NUOVO AGGIORNAMENTO",
                                               "新しいアップデートはありません", "새 업데이트 없음" },
        // the game's content (ContentUpdater.cs, LauncherVisual.Content.cs)
        ["CONTEÚDO NOVO"] = new[] { "NEW CONTENT", "NOUVEAU CONTENU", "NEUE INHALTE", "CONTENIDO NUEVO", "NUOVI CONTENUTI",
                                    "新しいコンテンツ", "새 콘텐츠" },
        ["CONTEÚDO NOVO: {0} PARA BAIXAR"] =
            new[] { "NEW CONTENT: {0} TO DOWNLOAD", "NOUVEAU CONTENU : {0} À TÉLÉCHARGER", "NEUE INHALTE: {0} ZUM HERUNTERLADEN",
                    "CONTENIDO NUEVO: {0} PARA DESCARGAR", "NUOVI CONTENUTI: {0} DA SCARICARE",
                    "新しいコンテンツ: ダウンロード {0}", "새 콘텐츠: 다운로드 {0}" },
        ["BAIXAR  ·  {0}"] = new[] { "DOWNLOAD  ·  {0}", "TÉLÉCHARGER  ·  {0}", "HERUNTERLADEN  ·  {0}", "DESCARGAR  ·  {0}",
                                    "SCARICA  ·  {0}", "ダウンロード  ·  {0}", "다운로드  ·  {0}" },
        ["ATUALIZAR O CONTEÚDO"] =
            new[] { "UPDATE THE CONTENT", "METTRE À JOUR", "AKTUALISIEREN", "ACTUALIZAR", "AGGIORNA", "コンテンツを更新",
                    "콘텐츠 업데이트" },
        ["PARAR  ·  {0}%"] = new[] { "STOP  ·  {0}%", "ARRÊTER  ·  {0} %", "ANHALTEN  ·  {0} %", "DETENER  ·  {0} %",
                                     "FERMA  ·  {0}%", "停止  ·  {0}%", "중지  ·  {0}%" },
        ["CONTEÚDO DO JOGO"] = new[] { "GAME CONTENT", "CONTENU DU JEU", "SPIELINHALTE", "CONTENIDO DEL JUEGO",
                                       "CONTENUTI DEL GIOCO", "ゲームのコンテンツ", "게임 콘텐츠" },
        ["Há {0} para baixar. Seus saves, ajustes e mods ficam como estão, e dá para jogar enquanto baixa."] =
            new[] { "{0} to download. Your saves, settings and own mods stay as they are, and you can play while it downloads.",
                    "{0} à télécharger. Vos sauvegardes, réglages et mods restent tels quels, et vous pouvez jouer pendant le téléchargement.",
                    "{0} zum Herunterladen. Speicherstände, Einstellungen und eigene Mods bleiben, wie sie sind; spielen geht dabei auch.",
                    "{0} para descargar. Tus partidas, ajustes y mods quedan como están, y puedes jugar mientras se descarga.",
                    "{0} da scaricare. I tuoi salvataggi, impostazioni e mod restano come sono, e puoi giocare durante il download.",
                    "ダウンロード {0}。セーブ、設定、自分の MOD はそのまま残り、ダウンロード中も遊べます。",
                    "다운로드 {0}. 세이브, 설정, 직접 넣은 모드는 그대로 유지되며, 다운로드 중에도 플레이할 수 있습니다." },
        ["Parado. O que já foi baixado fica guardado e continua daqui."] =
            new[] { "Stopped. What was downloaded is kept, and it goes on from here.",
                    "Arrêté. Ce qui est téléchargé est conservé et reprendra ici.",
                    "Angehalten. Das Heruntergeladene bleibt erhalten und geht von hier weiter.",
                    "Detenido. Lo descargado se conserva y continúa desde aquí.",
                    "Fermato. Ciò che è stato scaricato resta e riprende da qui.",
                    "停止しました。ダウンロード済みの分は残り、ここから再開します。",
                    "중지했습니다. 받은 내용은 남아 있으며 여기서 이어집니다." },
        ["CONTEÚDO ATUALIZADO"] = new[] { "CONTENT UPDATED", "CONTENU MIS À JOUR", "INHALTE AKTUALISIERT", "CONTENIDO ACTUALIZADO",
                                          "CONTENUTI AGGIORNATI", "コンテンツを更新しました", "콘텐츠 업데이트 완료" },
        ["Conteúdo atualizado. Os arquivos que você tinha mudado estão guardados em {0}."] =
            new[] { "Content updated. The files you had changed are kept in {0}.",
                    "Contenu mis à jour. Les fichiers que vous aviez modifiés sont conservés dans {0}.",
                    "Inhalte aktualisiert. Die von dir geänderten Dateien liegen in {0}.",
                    "Contenido actualizado. Los archivos que habías cambiado están guardados en {0}.",
                    "Contenuti aggiornati. I file che avevi modificato sono conservati in {0}.",
                    "コンテンツを更新しました。変更していたファイルは {0} に保管されています。",
                    "콘텐츠를 업데이트했습니다. 직접 바꾼 파일은 {0}에 보관됩니다." },
        ["Baixar também as capas, a caixa 3D e os rostos em HD do Codec? São opcionais."] =
            new[] { "Download the box covers, the 3D box and the HD Codec faces too? They are optional.",
                    "Télécharger aussi les jaquettes, la boîte 3D et les visages HD du Codec ? C'est facultatif.",
                    "Auch die Cover, die 3D-Hülle und die HD-Codec-Gesichter herunterladen? Sie sind optional.",
                    "¿Descargar también las portadas, la caja 3D y las caras del Códec en HD? Son opcionales.",
                    "Scaricare anche le copertine, la custodia 3D e i volti HD del Codec? Sono facoltativi.",
                    "ジャケット、3D ケース、HD の無線の顔もダウンロードしますか？(任意)",
                    "표지, 3D 케이스, HD 코덱 얼굴도 다운로드할까요? 선택 사항입니다." },
        ["Conferindo os arquivos do jogo"] =
            new[] { "Checking the game's files", "Vérification des fichiers du jeu", "Spieldateien werden geprüft",
                    "Comprobando los archivos del juego", "Controllo dei file del gioco", "ゲームのファイルを確認中",
                    "게임 파일 확인 중" },
        ["Trocando os arquivos"] = new[] { "Putting the files in place", "Mise en place des fichiers", "Dateien werden eingesetzt",
                                           "Colocando los archivos", "Sistemazione dei file", "ファイルを配置中", "파일 배치 중" },
        ["Feche o jogo para terminar a atualização"] =
            new[] { "Close the game to finish the update", "Fermez le jeu pour terminer la mise à jour",
                    "Schließe das Spiel, um das Update abzuschließen", "Cierra el juego para terminar la actualización",
                    "Chiudi il gioco per completare l'aggiornamento", "更新を終えるにはゲームを閉じてください",
                    "업데이트를 마치려면 게임을 닫으세요" },
        ["O conteúdo do jogo está sendo atualizado: espere terminar."] =
            new[] { "The game's content is being updated: wait for it to finish.",
                    "Le contenu du jeu est en cours de mise à jour : attendez la fin.",
                    "Die Spielinhalte werden gerade aktualisiert: bitte warten.",
                    "El contenido del juego se está actualizando: espera a que termine.",
                    "I contenuti del gioco sono in aggiornamento: attendi la fine.",
                    "ゲームのコンテンツを更新中です。終わるまでお待ちください。", "게임 콘텐츠를 업데이트하는 중입니다. 끝날 때까지 기다리세요." },
        ["Falta uma ferramenta do launcher, ou ela mudou: {0}. Clique em VERIFICAR para baixá-la de novo."] =
            new[] { "A tool of the launcher is missing or was changed: {0}. Click CHECK to download it again.",
                    "Un outil du launcher manque ou a été modifié : {0}. Cliquez sur VÉRIFIER pour le retélécharger.",
                    "Ein Werkzeug des Launchers fehlt oder wurde verändert: {0}. Klicke auf PRÜFEN, um es neu zu laden.",
                    "Falta una herramienta del launcher o ha cambiado: {0}. Haz clic en BUSCAR para descargarla de nuevo.",
                    "Manca uno strumento del launcher o è stato modificato: {0}. Clicca su VERIFICA per riscaricarlo.",
                    "ランチャーのツールがないか、変更されています: {0}。「確認」をクリックすると再ダウンロードします。",
                    "런처 도구가 없거나 변경되었습니다: {0}. '확인'을 클릭하면 다시 받습니다." },
        ["A lista de conteúdo do servidor não é a desta versão. Nada foi mudado: tente mais tarde."] =
            new[] { "The server's content list is not this version's. Nothing was changed: try again later.",
                    "La liste de contenu du serveur n'est pas celle de cette version. Rien n'a été modifié : réessayez plus tard.",
                    "Die Inhaltsliste des Servers gehört nicht zu dieser Version. Nichts wurde geändert: später erneut versuchen.",
                    "La lista de contenido del servidor no es la de esta versión. No se cambió nada: inténtalo más tarde.",
                    "L'elenco dei contenuti del server non è di questa versione. Nulla è stato modificato: riprova più tardi.",
                    "サーバーのコンテンツ一覧がこのバージョンのものではありません。何も変更していません。後でもう一度お試しください。",
                    "서버의 콘텐츠 목록이 이 버전의 것이 아닙니다. 변경된 것은 없습니다. 나중에 다시 시도하세요." },

        ["Baixando "] = new[] { "Downloading ", "Téléchargement de ", "Lade ", "Descargando ", "Download di ",
                                "ダウンロード中 ", "다운로드 중 " },
        ["Instalando "] = new[] { "Installing ", "Installation de ", "Installiere ", "Instalando ", "Installazione di ",
                                  "インストール中 ", "설치 중 " },
        ["Atualizado para "] = new[] { "Updated to ", "Mis à jour vers ", "Aktualisiert auf ", "Actualizado a ",
                                       "Aggiornato a ", "更新済み: ", "업데이트됨: " },
        // ---- installer
        ["ABRIR O LAUNCHER  ›"] =
            new[] { "OPEN THE LAUNCHER  ›", "OUVRIR LE LAUNCHER  ›", "LAUNCHER ÖFFNEN  ›", "ABRIR EL LAUNCHER  ›",
                    "APRI IL LAUNCHER  ›", "ランチャーを開く  ›", "런처 열기  ›" },
        ["ALTERAR"] = new[] { "CHANGE", "MODIFIER", "ÄNDERN", "CAMBIAR", "CAMBIA", "変更", "변경" },
        ["Abra o launcher pela pasta onde o jogo foi instalado."] =
            new[] { "Open the launcher from the folder the game was installed to.",
                    "Ouvrez le launcher depuis le dossier d'installation du jeu.",
                    "Öffne den Launcher im Installationsordner des Spiels.",
                    "Abre el launcher desde la carpeta donde se instaló el juego.",
                    "Apri il launcher dalla cartella in cui è installato il gioco.",
                    "ゲームをインストールしたフォルダーからランチャーを開いてください。",
                    "게임을 설치한 폴더에서 런처를 여세요." },
        ["América do Norte"] = new[] { "North America", "Amérique du Nord", "Nordamerika", "Norteamérica",
                                       "Nord America", "北米", "북미" },
        ["Arraste as ISOs para a janela ou use PROCURAR. O par é achado sozinho."] =
            new[] { "Drag the ISOs onto the window or use BROWSE. The pair is found on its own.",
                    "Glissez les ISO dans la fenêtre ou utilisez PARCOURIR. La paire est trouvée seule.",
                    "ISOs ins Fenster ziehen oder DURCHSUCHEN nutzen. Das Paar wird selbst gefunden.",
                    "Arrastra las ISO a la ventana o usa EXAMINAR. El par se encuentra solo.",
                    "Trascina le ISO nella finestra o usa SFOGLIA. La coppia viene trovata da sola.",
                    "ISOをウィンドウにドラッグするか「参照」を使います。2枚目は自動で見つかります。",
                    "ISO를 창에 끌어 놓거나 찾아보기를 누르세요. 짝은 자동으로 찾습니다." },
        ["Atalho: "] = new[] { "Shortcut: ", "Raccourci : ", "Verknüpfung: ", "Acceso directo: ", "Collegamento: ",
                               "ショートカット: ", "바로 가기: " },
        [" Atalho criado na Área de Trabalho."] =
            new[] { " Shortcut created on the Desktop.", " Raccourci créé sur le Bureau.",
                    " Verknüpfung auf dem Desktop erstellt.", " Acceso directo creado en el Escritorio.",
                    " Collegamento creato sul Desktop.", " デスクトップにショートカットを作成しました。",
                    " 바탕 화면에 바로 가기를 만들었습니다." },
        ["CANCELAR"] = new[] { "CANCEL", "ANNULER", "ABBRECHEN", "CANCELAR", "ANNULLA", "キャンセル", "취소" },
        ["CENTRAL DE OPERAÇÕES"] =
            new[] { "OPERATIONS CENTER", "CENTRE D'OPÉRATIONS", "EINSATZZENTRALE", "CENTRAL DE OPERACIONES",
                    "CENTRALE OPERATIVA", "作戦司令室", "작전 사령실" },
        ["Cada arquivo é conferido por SHA-256 enquanto é copiado. Nada fora da pasta nova é alterado."] = new
        [] { "Every file is checked by SHA-256 as it is copied. Nothing outside the new folder is changed.",
             "Chaque fichier est vérifié par SHA-256 pendant la copie. Rien hors du nouveau dossier n'est modifié.",
             "Jede Datei wird beim Kopieren per SHA-256 geprüft. Außerhalb des neuen Ordners ändert sich nichts.",
             "Cada archivo se verifica por SHA-256 al copiarse. Nada fuera de la carpeta nueva se modifica.",
             "Ogni file è verificato con SHA-256 durante la copia. Nulla fuori dalla nuova cartella viene modificato.",
             "各ファイルはコピー中にSHA-256で検証されます。新しいフォルダー以外は変更されません。",
             "모든 파일은 복사하면서 SHA-256으로 확인합니다. 새 폴더 밖은 바꾸지 않습니다." },
        ["Cancelando…"] = new[] { "Cancelling…", "Annulation…", "Abbrechen…", "Cancelando…", "Annullamento…",
                                  "キャンセル中…", "취소하는 중…" },
        ["Cancelar a instalação em andamento?"] =
            new[] { "Cancel the installation in progress?", "Annuler l'installation en cours ?",
                    "Laufende Installation abbrechen?", "¿Cancelar la instalación en curso?",
                    "Annullare l'installazione in corso?", "進行中のインストールをキャンセルしますか？",
                    "진행 중인 설치를 취소할까요?" },
        ["Coreia"] = new[] { "Korea", "Corée", "Korea", "Corea", "Corea", "韓国", "한국" },
        ["Criar atalho na Área de Trabalho"] =
            new[] { "Create a Desktop shortcut", "Créer un raccourci sur le Bureau", "Desktop-Verknüpfung erstellen",
                    "Crear acceso directo en el Escritorio", "Crea collegamento sul Desktop",
                    "デスクトップにショートカットを作成", "바탕 화면에 바로 가기 만들기" },
        ["Capas, caixa 3D e artes laterais — opcional (recomendado)"] =
            new[] { "Box covers, 3D box and side art — optional (recommended)",
                    "Jaquettes, boîte 3D et décors latéraux — facultatif (recommandé)",
                    "Cover, 3D-Hülle und Seitenbilder — optional (empfohlen)",
                    "Portadas, caja 3D y arte lateral — opcional (recomendado)",
                    "Copertine, custodia 3D e decorazioni laterali — facoltativo (consigliato)",
                    "ジャケット・3Dケース・サイドアート（任意・推奨）", "표지, 3D 케이스, 측면 아트 — 선택 (권장)" },
        ["DESTINO (pasta nova)"] =
            new[] { "DESTINATION (new folder)", "DESTINATION (nouveau dossier)", "ZIEL (neuer Ordner)",
                    "DESTINO (carpeta nueva)", "DESTINAZIONE (nuova cartella)", "インストール先（新しいフォルダー）",
                    "설치 위치 (새 폴더)" },
        ["DESTINO"] =
            new[] { "DESTINATION", "DESTINATION", "ZIEL", "DESTINO", "DESTINAZIONE", "インストール先", "설치 위치" },
        ["DISCO 1"] = new[] { "DISC 1", "DISQUE 1", "DISC 1", "DISCO 1", "DISCO 1", "ディスク1", "디스크 1" },
        ["DISCO 2"] = new[] { "DISC 2", "DISQUE 2", "DISC 2", "DISCO 2", "DISCO 2", "ディスク2", "디스크 2" },
        ["DISCOS"] = new[] { "DISCS", "DISQUES", "DISCS", "DISCOS", "DISCHI", "ディスク", "디스크" },
        ["Disco 1"] = new[] { "Disc 1", "Disque 1", "Disc 1", "Disco 1", "Disco 1", "ディスク1", "디스크 1" },
        ["Disco 2"] = new[] { "Disc 2", "Disque 2", "Disc 2", "Disco 2", "Disco 2", "ディスク2", "디스크 2" },
        [" · disco "] =
            new[] { " · disc ", " · disque ", " · Disc ", " · disco ", " · disco ", " · ディスク", " · 디스크 " },
        ["EM OPERAÇÃO…"] = new[] { "IN OPERATION…", "EN OPÉRATION…", "IM EINSATZ…", "EN OPERACIÓN…", "IN OPERAZIONE…",
                                   "作戦中…", "작전 중…" },
        ["Edição "] = new[] { "Edition ", "Édition ", "Edition ", "Edición ", "Edizione ", "エディション ", "에디션 " },
        ["Edição detectada: "] =
            new[] { "Edition found: ", "Édition détectée : ", "Erkannte Edition: ", "Edición detectada: ",
                    "Edizione rilevata: ", "検出したエディション: ", "감지된 에디션: " },
        [" (confirmada pelo hash na instalação)"] =
            new[] { " (confirmed by hash during installation)", " (confirmée par hash à l'installation)",
                    " (per Hash bei der Installation bestätigt)", " (confirmada por hash en la instalación)",
                    " (confermata dall'hash durante l'installazione)", "（インストール時にハッシュで確認）",
                    " (설치 중 해시로 확인)" },
        [" instalada em:"] = new[] { " installed in:", " installée dans :", " installiert in:", " instalada en:",
                                     " installata in:", " のインストール先:", " 설치 위치:" },
        ["EDIÇÃO"] = new[] { "EDITION", "ÉDITION", "EDITION", "EDICIÓN", "EDIZIONE", "エディション", "에디션" },
        ["Em operação. O launcher volta quando o jogo fechar."] =
            new[] { "In operation. The launcher returns when the game closes.",
                    "En opération. Le launcher revient à la fermeture du jeu.",
                    "Im Einsatz. Der Launcher kehrt zurück, wenn das Spiel endet.",
                    "En operación. El launcher vuelve al cerrar el juego.",
                    "In operazione. Il launcher torna alla chiusura del gioco.",
                    "作戦中。ゲームを閉じるとランチャーに戻ります。", "작전 중. 게임을 닫으면 런처로 돌아옵니다." },
        ["Escolha os dois discos"] =
            new[] { "Choose both discs", "Choisissez les deux disques", "Wähle beide Discs", "Elige los dos discos",
                    "Scegli i due dischi", "2枚のディスクを選んでください", "디스크 두 장을 고르세요" },
        ["Europa"] = new[] { "Europe", "Europe", "Europa", "Europa", "Europa", "ヨーロッパ", "유럽" },
        ["FECHAR"] = new[] { "CLOSE", "FERMER", "SCHLIESSEN", "CERRAR", "CHIUDI", "閉じる", "닫기" },
        ["IDIOMA"] = new[] { "LANGUAGE", "LANGUE", "SPRACHE", "IDIOMA", "LINGUA", "言語", "언어" },
        ["INSTALAR  ›"] = new[] { "INSTALL  ›", "INSTALLER  ›", "INSTALLIEREN  ›", "INSTALAR  ›", "INSTALLA  ›",
                                  "インストール  ›", "설치  ›" },
        ["INSTALAÇÃO NÃO ENCONTRADA"] =
            new[] { "INSTALLATION NOT FOUND", "INSTALLATION INTROUVABLE", "INSTALLATION NICHT GEFUNDEN",
                    "INSTALACIÓN NO ENCONTRADA", "INSTALLAZIONE NON TROVATA", "インストールが見つかりません",
                    "설치를 찾을 수 없음" },
        ["INSTALAÇÃO"] = new[] { "INSTALLATION", "INSTALLATION", "INSTALLATION", "INSTALACIÓN", "INSTALLAZIONE",
                                 "インストール", "설치" },
        ["Imagens de disco (*.iso;*.gcm)|*.iso;*.gcm|Todos os arquivos|*.*"] =
            new[] { "Disc images (*.iso;*.gcm)|*.iso;*.gcm|All files|*.*",
                    "Images disque (*.iso;*.gcm)|*.iso;*.gcm|Tous les fichiers|*.*",
                    "Disc-Images (*.iso;*.gcm)|*.iso;*.gcm|Alle Dateien|*.*",
                    "Imágenes de disco (*.iso;*.gcm)|*.iso;*.gcm|Todos los archivos|*.*",
                    "Immagini disco (*.iso;*.gcm)|*.iso;*.gcm|Tutti i file|*.*",
                    "ディスクイメージ (*.iso;*.gcm)|*.iso;*.gcm|すべてのファイル|*.*",
                    "디스크 이미지 (*.iso;*.gcm)|*.iso;*.gcm|모든 파일|*.*" },
        ["Instalar"] = new[] { "Install", "Installer", "Installieren", "Instalar", "Installa", "インストール", "설치" },
        ["Instalação cancelada: nada foi deixado no destino."] =
            new[] { "Installation cancelled: nothing was left in the destination.",
                    "Installation annulée : rien n'a été laissé dans la destination.",
                    "Installation abgebrochen: am Ziel blieb nichts zurück.",
                    "Instalación cancelada: no quedó nada en el destino.",
                    "Installazione annullata: nulla è rimasto nella destinazione.",
                    "インストールをキャンセルしました。インストール先には何も残っていません。",
                    "설치를 취소했습니다. 설치 위치에 남은 것은 없습니다." },
        ["Instalação concluída e conferida."] =
            new[] { "Installation finished and verified.", "Installation terminée et vérifiée.",
                    "Installation abgeschlossen und geprüft.", "Instalación terminada y verificada.",
                    "Installazione completata e verificata.", "インストールが完了し、検証しました。",
                    "설치를 마치고 확인했습니다." },
        ["Japão"] = new[] { "Japan", "Japon", "Japan", "Japón", "Giappone", "日本", "일본" },
        ["JOGAR  ›"] = new[] { "PLAY  ›", "JOUER  ›", "SPIELEN  ›", "JUGAR  ›", "GIOCA  ›", "プレイ  ›", "플레이  ›" },
        ["Jogo encerrado."] = new[] { "Game closed.", "Jeu fermé.", "Spiel beendet.", "Juego cerrado.", "Gioco chiuso.",
                                      "ゲームを終了しました。", "게임이 종료되었습니다." },
        ["LICENÇAS"] = new[] { "LICENSES", "LICENCES", "LIZENZEN", "LICENCIAS", "LICENZE", "ライセンス", "라이선스" },
        ["Não parece um disco do jogo"] =
            new[] { "This does not look like a game disc", "Ceci ne ressemble pas à un disque du jeu",
                    "Das sieht nicht nach einer Spiel-Disc aus", "No parece un disco del juego",
                    "Non sembra un disco del gioco", "ゲームのディスクではないようです",
                    "게임 디스크가 아닌 것 같습니다" },
        ["OPERAÇÃO PRONTA"] = new[] { "OPERATION READY", "OPÉRATION PRÊTE", "EINSATZBEREIT", "OPERACIÓN LISTA",
                                      "OPERAZIONE PRONTA", "作戦準備完了", "작전 준비 완료" },
        ["Onde instalar (uma pasta MGSTT-2.1 nova é criada dentro)"] =
            new[] { "Where to install (a new MGSTT-2.1 folder is created inside)",
                    "Où installer (un nouveau dossier MGSTT-2.1 est créé dedans)",
                    "Installationsort (darin wird ein neuer Ordner MGSTT-2.1 erstellt)",
                    "Dónde instalar (se crea dentro una carpeta MGSTT-2.1 nueva)",
                    "Dove installare (dentro viene creata una nuova cartella MGSTT-2.1)",
                    "インストール先（中に新しい MGSTT-2.1 フォルダーを作成）",
                    "설치 위치 (안에 새 MGSTT-2.1 폴더를 만듭니다)" },
        ["Os saves ficam em Profile\\saves dentro dessa pasta."] =
            new[] { "Saves live in Profile\\saves inside that folder.",
                    "Les sauvegardes sont dans Profile\\saves de ce dossier.",
                    "Spielstände liegen in Profile\\saves in diesem Ordner.",
                    "Las partidas están en Profile\\saves dentro de esa carpeta.",
                    "I salvataggi sono in Profile\\saves dentro quella cartella.",
                    "セーブはそのフォルダー内の Profile\\saves にあります。",
                    "세이브는 그 폴더 안의 Profile\\saves에 있습니다." },
        ["PASTA DE SAVES"] = new[] { "SAVES FOLDER", "DOSSIER DES SAUVEGARDES", "SPIELSTAND-ORDNER",
                                     "CARPETA DE PARTIDAS", "CARTELLA SALVATAGGI", "セーブフォルダー", "세이브 폴더" },
        ["PREPARAR OPERAÇÃO"] = new[] { "PREPARE OPERATION", "PRÉPARER L'OPÉRATION", "EINSATZ VORBEREITEN",
                                        "PREPARAR OPERACIÓN", "PREPARA OPERAZIONE", "作戦準備", "작전 준비" },
        ["PROCURAR"] = new[] { "BROWSE", "PARCOURIR", "DURCHSUCHEN", "EXAMINAR", "SFOGLIA", "参照", "찾아보기" },
        ["■ Pronto."] =
            new[] { "■ Ready.", "■ Prêt.", "■ Bereit.", "■ Listo.", "■ Pronto.", "■ 準備完了。", "■ 준비 완료." },
        ["Espaço: precisa de {0:0.0} GB · livre {1:0.0} GB em {2}"] =
            new[] { "Space: needs {0:0.0} GB · {1:0.0} GB free on {2}",
                    "Espace : {0:0.0} Go requis · {1:0.0} Go libres sur {2}",
                    "Speicher: {0:0.0} GB nötig · {1:0.0} GB frei auf {2}",
                    "Espacio: necesita {0:0.0} GB · {1:0.0} GB libres en {2}",
                    "Spazio: servono {0:0.0} GB · {1:0.0} GB liberi su {2}",
                    "必要な空き容量 {0:0.0} GB · {2} の空き {1:0.0} GB",
                    "필요한 공간 {0:0.0} GB · {2}의 여유 공간 {1:0.0} GB" },
        ["   ·   faltam {0}"] = new[] { "   ·   {0} left", "   ·   reste {0}", "   ·   noch {0}", "   ·   faltan {0}",
                                        "   ·   mancano {0}", "   ·   残り {0}", "   ·   남은 시간 {0}" },
        ["Etapa {0} de {1}   ·   {2:0}%"] =
            new[] { "Step {0} of {1}   ·   {2:0}%", "Étape {0} sur {1}   ·   {2:0}%", "Schritt {0} von {1}   ·   {2:0}%",
                    "Etapa {0} de {1}   ·   {2:0}%", "Fase {0} di {1}   ·   {2:0}%", "ステップ {0} / {1}   ·   {2:0}%",
                    "단계 {0} / {1}   ·   {2:0}%" },
        // progress phases
        ["Copiando e conferindo o Disco 1"] =
            new[] { "Copying and checking Disc 1", "Copie et vérification du disque 1",
                    "Disc 1 wird kopiert und geprüft", "Copiando y verificando el disco 1",
                    "Copia e verifica del disco 1", "ディスク1をコピーして検証中", "디스크 1 복사 및 확인 중" },
        ["Copiando e conferindo o Disco 2"] =
            new[] { "Copying and checking Disc 2", "Copie et vérification du disque 2",
                    "Disc 2 wird kopiert und geprüft", "Copiando y verificando el disco 2",
                    "Copia e verifica del disco 2", "ディスク2をコピーして検証中", "디스크 2 복사 및 확인 중" },
        ["Instalando a edição "] =
            new[] { "Installing the edition ", "Installation de l'édition ", "Installiere Edition ",
                    "Instalando la edición ", "Installazione dell'edizione ", "エディションをインストール中 ",
                    "에디션 설치 중 " },
        ["Baixando o pacote "] =
            new[] { "Downloading pack ", "Téléchargement du paquet ", "Lade Paket ", "Descargando el paquete ",
                    "Download del pacchetto ", "パックをダウンロード中 ", "팩 다운로드 중 " },
        ["Lendo o pacote "] = new[] { "Reading pack ", "Lecture du paquet ", "Lese Paket ", "Leyendo el paquete ",
                                      "Lettura del pacchetto ", "パックを読み込み中 ", "팩 읽는 중 " },
        ["Descompactando "] = new[] { "Unpacking ", "Décompression de ", "Entpacke ", "Descomprimiendo ",
                                      "Estrazione di ", "展開中 ", "압축 해제 중 " },
        ["Montando os mods a partir dos seus discos"] =
            new[] { "Building the mods from your discs", "Création des mods à partir de vos disques",
                    "Mods werden aus deinen Discs erstellt", "Creando los mods a partir de tus discos",
                    "Creazione delle mod dai tuoi dischi", "お使いのディスクからMODを作成中",
                    "디스크에서 모드를 만드는 중" },
        ["Montando as cenas a 60 quadros"] =
            new[] { "Building the 60 fps cutscenes", "Création des cinématiques à 60 i/s",
                    "60-FPS-Zwischensequenzen werden erstellt", "Creando las cinemáticas a 60 fps",
                    "Creazione dei filmati a 60 fps", "60fpsのムービーを作成中", "60fps 컷신을 만드는 중" },
        ["Preparando o perfil"] =
            new[] { "Preparing the profile", "Préparation du profil", "Profil wird vorbereitet", "Preparando el perfil",
                    "Preparazione del profilo", "プロファイルを準備中", "프로필 준비 중" },
        ["Instalação concluída"] =
            new[] { "Installation finished", "Installation terminée", "Installation abgeschlossen",
                    "Instalación terminada", "Installazione completata", "インストール完了", "설치 완료" },
        // SAVES: GameCube saves from any region, converted to the installed edition
        ["SAVES"] = new[] { "SAVES", "SAUVEGARDES", "SPIELSTÄNDE", "PARTIDAS", "SALVATAGGI", "セーブ", "세이브" },
        ["PROCURAR NO DOLPHIN"] =
            new[] { "FIND IN DOLPHIN", "CHERCHER DANS DOLPHIN", "IN DOLPHIN SUCHEN", "BUSCAR EN DOLPHIN",
                    "CERCA IN DOLPHIN", "DOLPHINから探す", "DOLPHIN에서 찾기" },
        ["ESCOLHER ARQUIVO"] = new[] { "CHOOSE FILE", "CHOISIR UN FICHIER", "DATEI WÄHLEN", "ELEGIR ARCHIVO",
                                       "SCEGLI FILE", "ファイルを選ぶ", "파일 선택" },
        ["IMPORTAR"] = new[] { "IMPORT", "IMPORTER", "IMPORTIEREN", "IMPORTAR", "IMPORTA", "インポート", "가져오기" },
        ["IMPORTAR {0} SAVES"] = new[] { "IMPORT {0} SAVES", "IMPORTER {0} SAUVEGARDES", "{0} SPIELSTÄNDE IMPORTIEREN",
                                         "IMPORTAR {0} PARTIDAS", "IMPORTA {0} SALVATAGGI", "{0}件のセーブをインポート",
                                         "세이브 {0}개 가져오기" },
        ["Saves do GameCube de qualquer região: o launcher converte na hora para a sua edição."] = new
        [] { "GameCube saves from any region: the launcher converts them to your edition right away.",
             "Sauvegardes GameCube de n'importe quelle région : le launcher les convertit aussitôt pour votre édition.",
             "GameCube-Spielstände aus jeder Region: Der Launcher wandelt sie sofort für deine Edition um.",
             "Partidas de GameCube de cualquier región: el launcher las convierte al momento para tu edición.",
             "Salvataggi GameCube di qualsiasi regione: il launcher li converte subito per la tua edizione.",
             "どの地域のゲームキューブのセーブも、ランチャーがすぐにあなたの版へ変換します。",
             "어느 지역의 게임큐브 세이브든 런처가 바로 내 판으로 변환합니다." },
        ["PROCURAR NO DOLPHIN acha sozinho os cartões de memória do Dolphin."] =
            new[] { "FIND IN DOLPHIN finds Dolphin's memory cards by itself.",
                    "CHERCHER DANS DOLPHIN trouve tout seul les cartes mémoire de Dolphin.",
                    "IN DOLPHIN SUCHEN findet Dolphins Speicherkarten von selbst.",
                    "BUSCAR EN DOLPHIN encuentra solo las tarjetas de memoria de Dolphin.",
                    "CERCA IN DOLPHIN trova da solo le memory card di Dolphin.",
                    "「DOLPHINから探す」でDolphinのメモリーカードを自動で見つけます。",
                    "DOLPHIN에서 찾기는 Dolphin의 메모리 카드를 자동으로 찾습니다." },
        ["ESCOLHER ARQUIVO, ou arraste para esta janela: cartão .raw ou saves .gci .gcs .sav (Dolphin, Nintendont)."] =
            new
        [] { "CHOOSE FILE, or drag onto this window: a .raw card or .gci .gcs .sav saves (Dolphin, Nintendont).",
             "CHOISIR UN FICHIER, ou glissez-le sur cette fenêtre : carte .raw ou sauvegardes .gci .gcs .sav (Dolphin, Nintendont).",
             "DATEI WÄHLEN oder auf dieses Fenster ziehen: eine .raw-Karte oder .gci .gcs .sav (Dolphin, Nintendont).",
             "ELEGIR ARCHIVO, o arrástralo a esta ventana: tarjeta .raw o partidas .gci .gcs .sav (Dolphin, Nintendont).",
             "SCEGLI FILE, o trascinalo su questa finestra: memory card .raw o salvataggi .gci .gcs .sav (Dolphin, Nintendont).",
             "「ファイルを選ぶ」か、このウィンドウにドラッグ：.raw カード、または .gci .gcs .sav のセーブ（Dolphin、Nintendont）。",
             "파일 선택 또는 이 창으로 끌어 놓기: .raw 카드나 .gci .gcs .sav 세이브 (Dolphin, Nintendont)." },
        ["A conversão é na hora; o cartão anterior fica guardado em Profile\\saves\\backup."] =
            new[] { "The conversion is instant; the previous card is kept in Profile\\saves\\backup.",
                    "La conversion est immédiate ; l'ancienne carte est gardée dans Profile\\saves\\backup.",
                    "Die Umwandlung ist sofort; die vorige Karte bleibt in Profile\\saves\\backup.",
                    "La conversión es al momento; la tarjeta anterior se guarda en Profile\\saves\\backup.",
                    "La conversione è immediata; la memory card precedente resta in Profile\\saves\\backup.",
                    "変換はすぐに行われます。前のカードは Profile\\saves\\backup に保存されます。",
                    "변환은 바로 됩니다. 이전 카드는 Profile\\saves\\backup에 보관됩니다." },
        ["{0}  ·  {1} saves no cartão  ·  {2}/59 blocos livres"] =
            new[] { "{0}  ·  {1} saves on card  ·  {2}/59 blocks free",
                    "{0}  ·  {1} sauv. sur la carte  ·  {2}/59 blocs libres",
                    "{0}  ·  {1} auf der Karte  ·  {2}/59 Blöcke frei",
                    "{0}  ·  {1} partidas en tarjeta  ·  {2}/59 libres",
                    "{0}  ·  {1} sulla card  ·  {2}/59 blocchi liberi", "{0}  ·  カードに{1}件  ·  空き{2}/59",
                    "{0}  ·  카드에 {1}개  ·  {2}/59 블록 남음" },
        ["Nenhum cartão do Dolphin foi encontrado. Use ESCOLHER ARQUIVO."] =
            new[] { "No Dolphin memory card was found. Use CHOOSE FILE.",
                    "Aucune carte mémoire Dolphin trouvée. Utilisez CHOISIR UN FICHIER.",
                    "Keine Dolphin-Speicherkarte gefunden. Nutze DATEI WÄHLEN.",
                    "No se encontró ninguna tarjeta de Dolphin. Usa ELEGIR ARCHIVO.",
                    "Nessuna memory card di Dolphin trovata. Usa SCEGLI FILE.",
                    "Dolphinのメモリーカードが見つかりません。「ファイルを選ぶ」を使ってください。",
                    "Dolphin 메모리 카드를 찾지 못했습니다. 파일 선택을 사용하세요." },
        ["Nenhum save do Twin Snakes nesses arquivos."] =
            new[] { "No Twin Snakes saves in those files.", "Aucune sauvegarde de Twin Snakes dans ces fichiers.",
                    "Keine Twin-Snakes-Spielstände in diesen Dateien.",
                    "No hay partidas de Twin Snakes en esos archivos.",
                    "Nessun salvataggio di Twin Snakes in quei file.",
                    "そのファイルにTwin Snakesのセーブはありません。", "그 파일에는 Twin Snakes 세이브가 없습니다." },
        ["{0} saves encontrados: marque os que quiser e clique em IMPORTAR."] =
            new[] { "{0} saves found: tick the ones you want and click IMPORT.",
                    "{0} sauvegardes trouvées : cochez celles que vous voulez et cliquez sur IMPORTER.",
                    "{0} Spielstände gefunden: Wähle die gewünschten und klicke auf IMPORTIEREN.",
                    "{0} partidas encontradas: marca las que quieras y pulsa IMPORTAR.",
                    "{0} salvataggi trovati: seleziona quelli che vuoi e clicca IMPORTA.",
                    "{0}件のセーブが見つかりました。選んで「インポート」を押してください。",
                    "세이브 {0}개를 찾았습니다. 원하는 것을 고르고 가져오기를 누르세요." },
        ["Feche o jogo antes de importar saves."] =
            new[] { "Close the game before importing saves.", "Fermez le jeu avant d'importer des sauvegardes.",
                    "Schließe das Spiel, bevor du Spielstände importierst.",
                    "Cierra el juego antes de importar partidas.", "Chiudi il gioco prima di importare i salvataggi.",
                    "セーブをインポートする前にゲームを閉じてください。", "세이브를 가져오기 전에 게임을 닫으세요." },
        ["Nenhum save marcado."] = new[] { "No save selected.", "Aucune sauvegarde cochée.", "Kein Spielstand gewählt.",
                                           "Ninguna partida marcada.", "Nessun salvataggio selezionato.",
                                           "セーブが選ばれていません。", "선택한 세이브가 없습니다." },
        ["{0} saves convertidos para {1} e gravados no seu cartão."] =
            new[] { "{0} saves converted to {1} and written to your card.",
                    "{0} sauvegardes converties en {1} et écrites sur votre carte.",
                    "{0} Spielstände nach {1} umgewandelt und auf deine Karte geschrieben.",
                    "{0} partidas convertidas a {1} y guardadas en tu tarjeta.",
                    "{0} salvataggi convertiti in {1} e scritti sulla tua memory card.",
                    "{0}件のセーブを{1}に変換してカードに書き込みました。",
                    "세이브 {0}개를 {1}(으)로 변환해 카드에 저장했습니다." },
        // saves with problems, and the installer's report
        ["Arquivo curto demais: não é um save completo."] =
            new[] {
                "File too short: not a complete save.", "Fichier trop court : ce n'est pas une sauvegarde complète.",
                "Datei zu kurz: kein vollständiger Spielstand.", "Archivo demasiado corto: no es una partida completa.",
                "File troppo corto: non è un salvataggio completo.",
                "ファイルが短すぎます。完全なセーブではありません。", "파일이 너무 짧습니다. 완전한 세이브가 아닙니다."
            },
        ["Não é um save do Twin Snakes."] =
            new[] { "Not a Twin Snakes save.", "Ce n'est pas une sauvegarde de Twin Snakes.",
                    "Kein Twin-Snakes-Spielstand.", "No es una partida de Twin Snakes.",
                    "Non è un salvataggio di Twin Snakes.", "ツインスネークスのセーブではありません。",
                    "트윈 스네이크 세이브가 아닙니다." },
        ["Save danificado: a conferência (CRC) não bate."] =
            new[] { "Damaged save: the check (CRC) does not match.",
                    "Sauvegarde endommagée : le contrôle (CRC) ne correspond pas.",
                    "Beschädigter Spielstand: die Prüfsumme (CRC) stimmt nicht.",
                    "Partida dañada: la comprobación (CRC) no coincide.",
                    "Salvataggio danneggiato: il controllo (CRC) non corrisponde.",
                    "セーブが壊れています。チェック（CRC）が一致しません。",
                    "손상된 세이브: 검사값(CRC)이 맞지 않습니다." },
        ["Save de uma versão desconhecida do jogo."] =
            new[] { "Save from an unknown version of the game.", "Sauvegarde d'une version inconnue du jeu.",
                    "Spielstand einer unbekannten Spielversion.", "Partida de una versión desconocida del juego.",
                    "Salvataggio di una versione sconosciuta del gioco.", "不明なバージョンのゲームのセーブです。",
                    "알 수 없는 게임 버전의 세이브입니다." },
        ["ENVIAR RELATÓRIO"] = new[] { "SEND REPORT", "ENVOYER LE RAPPORT", "BERICHT SENDEN", "ENVIAR INFORME",
                                       "INVIA REPORT", "レポートを送る", "보고서 보내기" },
        ["GERANDO… {0:0}%"] = new[] { "CREATING… {0:0}%", "CRÉATION… {0:0}%", "ERSTELLE… {0:0}%", "GENERANDO… {0:0}%",
                                      "CREAZIONE… {0:0}%", "作成中… {0:0}%", "생성 중… {0:0}%" },
        ["Lendo os discos para o relatório (cerca de 1 minuto)…"] =
            new[] { "Reading the discs for the report (about 1 minute)…",
                    "Lecture des disques pour le rapport (environ 1 minute)…",
                    "Die Discs werden für den Bericht gelesen (etwa 1 Minute)…",
                    "Leyendo los discos para el informe (alrededor de 1 minuto)…",
                    "Lettura dei dischi per il report (circa 1 minuto)…",
                    "レポートのためにディスクを読み込み中（約1分）…", "보고서를 위해 디스크를 읽는 중(약 1분)…" },
        [
            "Relatório pronto e copiado. A página do GitHub abriu com ele preenchido: confira e clique em Submit new issue. Se não abriu, cole (Ctrl+V) numa issue nova."
        ] =
            new[] {
                "Report ready and copied. The GitHub page opened with it filled in: check it and click Submit new issue. If it did not open, paste it (Ctrl+V) into a new issue.",
                "Rapport prêt et copié. La page GitHub s'est ouverte déjà remplie : vérifiez-la et cliquez sur Submit new issue. Si elle ne s'est pas ouverte, collez-le (Ctrl+V) dans une nouvelle issue.",
                "Bericht fertig und kopiert. Die GitHub-Seite ist ausgefüllt geöffnet: prüfe sie und klicke auf Submit new issue. Falls sie nicht aufging, füge ihn (Strg+V) in ein neues Issue ein.",
                "Informe listo y copiado. La página de GitHub se abrió ya rellenada: revísala y pulsa Submit new issue. Si no se abrió, pégalo (Ctrl+V) en un issue nuevo.",
                "Report pronto e copiato. La pagina di GitHub si è aperta già compilata: controllala e clicca Submit new issue. Se non si è aperta, incollalo (Ctrl+V) in una nuova issue.",
                "レポートを作成してコピーしました。入力済みのGitHubページが開きました。内容を確認して Submit new issue を押してください。開かない場合は新しいissueに貼り付け（Ctrl+V）てください。",
                "보고서가 준비되어 복사되었습니다. 내용이 채워진 GitHub 페이지가 열렸습니다. 확인하고 Submit new issue를 누르세요. 열리지 않으면 새 이슈에 붙여넣으세요(Ctrl+V)."
            },
        ["Relatório pronto. A página do GitHub abriu com ele preenchido: confira e clique em Submit new issue."] = new
        [] { "Report ready. The GitHub page opened with it filled in: check it and click Submit new issue.",
             "Rapport prêt. La page GitHub s'est ouverte déjà remplie : vérifiez-la et cliquez sur Submit new issue.",
             "Bericht fertig. Die GitHub-Seite ist ausgefüllt geöffnet: prüfe sie und klicke auf Submit new issue.",
             "Informe listo. La página de GitHub se abrió ya rellenada: revísala y pulsa Submit new issue.",
             "Report pronto. La pagina di GitHub si è aperta già compilata: controllala e clicca Submit new issue.",
             "レポートを作成しました。入力済みのGitHubページが開きました。内容を確認して Submit new issue を押してください。",
             "보고서가 준비되었습니다. 내용이 채워진 GitHub 페이지가 열렸습니다. 확인하고 Submit new issue를 누르세요." },
        ["{0} já estavam no cartão."] =
            new[] { "{0} were already on the card.", "{0} étaient déjà sur la carte.", "{0} waren schon auf der Karte.",
                    "{0} ya estaban en la tarjeta.", "{0} erano già sulla memory card.",
                    "{0}件はすでにカードにありました。", "{0}개는 이미 카드에 있었습니다." },
        ["{0} não couberam: o cartão tem 59 blocos, 3 por save, e sempre sobra lugar para 1 save novo."] = new
        [] { "{0} did not fit: the card has 59 blocks, 3 per save, and room for 1 new save is always kept.",
             "{0} n'ont pas tenu : la carte a 59 blocs, 3 par sauvegarde, et on garde toujours la place d'une nouvelle sauvegarde.",
             "{0} passten nicht: Die Karte hat 59 Blöcke, 3 pro Spielstand, und Platz für 1 neuen Spielstand bleibt immer frei.",
             "{0} no cupieron: la tarjeta tiene 59 bloques, 3 por partida, y siempre queda sitio para 1 partida nueva.",
             "{0} non ci stavano: la memory card ha 59 blocchi, 3 per salvataggio, e resta sempre posto per 1 nuovo salvataggio.",
             "{0}件は入りませんでした。カードは59ブロック（セーブ1件で3）で、新しいセーブ1件分の空きを常に残します。",
             "{0}개는 들어가지 않았습니다. 카드는 59블록(세이브당 3)이고, 새 세이브 1개 자리는 항상 남겨 둡니다." },
        ["{0} danificados ficaram de fora."] =
            new[] { "{0} damaged ones were left out.", "{0} endommagées ont été laissées de côté.",
                    "{0} beschädigte wurden ausgelassen.", "{0} dañadas quedaron fuera.",
                    "{0} danneggiati sono stati esclusi.", "壊れた{0}件は除外しました。",
                    "손상된 {0}개는 제외했습니다." },
        ["O cartão de memória do jogo está danificado: nada foi mudado."] =
            new[] { "The game's memory card is damaged: nothing was changed.",
                    "La carte mémoire du jeu est endommagée : rien n'a été modifié.",
                    "Die Speicherkarte des Spiels ist beschädigt: Nichts wurde geändert.",
                    "La tarjeta de memoria del juego está dañada: no se cambió nada.",
                    "La memory card del gioco è danneggiata: non è stato cambiato nulla.",
                    "ゲームのメモリーカードが壊れています。何も変更していません。",
                    "게임의 메모리 카드가 손상되었습니다. 아무것도 바꾸지 않았습니다." },
        ["ÁREA"] = new[] { "AREA", "ZONE", "GEBIET", "ÁREA", "AREA", "エリア", "구역" },
        ["NO CARTÃO"] =
            new[] { "ON CARD", "SUR LA CARTE", "AUF KARTE", "EN TARJETA", "SULLA CARD", "カードにあり", "카드에 있음" },
        ["DANIFICADO"] = new[] { "DAMAGED", "ENDOMMAGÉE", "BESCHÄDIGT", "DAÑADA", "DANNEGGIATO", "破損", "손상됨" },
        ["Saves do GameCube"] =
            new[] { "GameCube saves", "Sauvegardes GameCube", "GameCube-Spielstände", "Partidas de GameCube",
                    "Salvataggi GameCube", "ゲームキューブのセーブ", "게임큐브 세이브" },
        ["Imagens de disco"] = new[] { "Disc images", "Images disque", "Disc-Images", "Imágenes de disco",
                                       "Immagini disco", "ディスクイメージ", "디스크 이미지" },
        ["O arquivo do disco está incompleto ou danificado."] =
            new[] { "The disc file is incomplete or damaged.", "Le fichier du disque est incomplet ou endommagé.",
                    "Die Disc-Datei ist unvollständig oder beschädigt.",
                    "El archivo del disco está incompleto o dañado.", "Il file del disco è incompleto o danneggiato.",
                    "ディスクのファイルが不完全か、破損しています。", "디스크 파일이 불완전하거나 손상되었습니다." },
        ["Todos os arquivos"] = new[] { "All files", "Tous les fichiers", "Alle Dateien", "Todos los archivos",
                                        "Tutti i file", "すべてのファイル", "모든 파일" },
        ["Escolha o cartão ou os saves"] =
            new[] { "Choose the card or the saves", "Choisissez la carte ou les sauvegardes",
                    "Wähle die Karte oder die Spielstände", "Elige la tarjeta o las partidas",
                    "Scegli la memory card o i salvataggi", "カードかセーブを選んでください",
                    "카드나 세이브를 고르세요" },
        // ---- erros do instalador e do launcher: a causa e o que fazer, no idioma escolhido
        ["Europa (PAL)"] = new[] { "Europe (PAL)", "Europe (PAL)", "Europa (PAL)", "Europa (PAL)", "Europa (PAL)",
                                   "ヨーロッパ（PAL）", "유럽 (PAL)" },
        ["Japão/Coreia"] = new[] { "Japan/Korea", "Japon/Corée", "Japan/Korea", "Japón/Corea", "Giappone/Corea",
                                   "日本/韓国", "일본/한국" },
        [
            "Em Documentos ou na Área de Trabalho, o Acesso controlado a pastas do Windows Defender também bloqueia programas novos."
        ] = new
        [] { "In Documents or on the Desktop, Windows Defender's Controlled folder access also blocks new programs.",
             "Dans Documents ou sur le Bureau, l'accès contrôlé aux dossiers de Windows Defender bloque aussi les nouveaux programmes.",
             "In Dokumente oder auf dem Desktop blockiert auch der überwachte Ordnerzugriff von Windows Defender neue Programme.",
             "En Documentos o en el Escritorio, el acceso controlado a carpetas de Windows Defender también bloquea programas nuevos.",
             "In Documenti o sul Desktop, anche l'accesso alle cartelle controllato di Windows Defender blocca i programmi nuovi.",
             "ドキュメントやデスクトップでは、Windows Defender の「コントロールされたフォルダー アクセス」も新しいプログラムをブロックします。",
             "문서나 바탕 화면에서는 Windows Defender의 '제어된 폴더 액세스'도 새 프로그램을 막습니다." },
        [
            "Falta a parte {0} do dump dividido ({1}.part{0}.iso). Deixe todas as partes .partN.iso juntas na mesma pasta."
        ] = new
        [] { "Part {0} of the split dump is missing ({1}.part{0}.iso). Keep all the .partN.iso parts together in the same folder.",
             "Il manque la partie {0} du dump découpé ({1}.part{0}.iso). Gardez toutes les parties .partN.iso ensemble dans le même dossier.",
             "Teil {0} des geteilten Dumps fehlt ({1}.part{0}.iso). Lege alle .partN.iso-Teile zusammen in denselben Ordner.",
             "Falta la parte {0} del dump dividido ({1}.part{0}.iso). Deja todas las partes .partN.iso juntas en la misma carpeta.",
             "Manca la parte {0} del dump diviso ({1}.part{0}.iso). Tieni tutte le parti .partN.iso insieme nella stessa cartella.",
             "分割されたダンプのパート{0}がありません（{1}.part{0}.iso）。.partN.iso のパートをすべて同じフォルダーに置いてください。",
             "분할된 덤프의 파트 {0}이(가) 없습니다({1}.part{0}.iso). .partN.iso 파트를 모두 같은 폴더에 두세요." },
        ["O Disco 1 é da edição {0} e o Disco 2 é da edição {1}: os dois precisam ser da mesma edição."] = new
        [] { "Disc 1 is from the {0} edition and Disc 2 from the {1} edition: both must be from the same edition.",
             "Le disque 1 est de l'édition {0} et le disque 2 de l'édition {1} : les deux doivent être de la même édition.",
             "Disc 1 stammt aus der Edition {0} und Disc 2 aus der Edition {1}: Beide müssen aus derselben Edition sein.",
             "El Disco 1 es de la edición {0} y el Disco 2 de la edición {1}: los dos deben ser de la misma edición.",
             "Il Disco 1 è dell'edizione {0} e il Disco 2 dell'edizione {1}: devono essere della stessa edizione.",
             "ディスク1は{0}版、ディスク2は{1}版です。2枚とも同じ版にしてください。",
             "디스크 1은 {0}판, 디스크 2는 {1}판입니다. 두 장 모두 같은 판이어야 합니다." },
        ["Nenhuma imagem de disco do jogo nessa pasta."] =
            new[] { "No disc image of the game in that folder.", "Aucune image disque du jeu dans ce dossier.",
                    "Kein Disc-Abbild des Spiels in diesem Ordner.",
                    "No hay ninguna imagen de disco del juego en esa carpeta.",
                    "Nessuna immagine disco del gioco in quella cartella.",
                    "そのフォルダーにゲームのディスクイメージがありません。",
                    "그 폴더에 게임 디스크 이미지가 없습니다." },
        ["A tabela de arquivos do disco está danificada."] =
            new[] { "The disc's file table is damaged.", "La table des fichiers du disque est endommagée.",
                    "Die Dateitabelle der Disc ist beschädigt.", "La tabla de archivos del disco está dañada.",
                    "La tabella dei file del disco è danneggiata.", "ディスクのファイルテーブルが壊れています。",
                    "디스크의 파일 테이블이 손상되었습니다." },
        [
            "O arquivo do disco está incompleto: faltam {0:0} MB no fim (download ou cópia interrompidos). Baixe ou copie de novo."
        ] = new
        [] { "The disc file is incomplete: {0:0} MB are missing at the end (download or copy was interrupted). Download or copy it again.",
             "Le fichier du disque est incomplet : il manque {0:0} Mo à la fin (téléchargement ou copie interrompus). Téléchargez-le ou copiez-le à nouveau.",
             "Die Disc-Datei ist unvollständig: Am Ende fehlen {0:0} MB (Download oder Kopie abgebrochen). Lade oder kopiere sie erneut.",
             "El archivo del disco está incompleto: faltan {0:0} MB al final (descarga o copia interrumpidas). Descárgalo o cópialo de nuevo.",
             "Il file del disco è incompleto: mancano {0:0} MB alla fine (download o copia interrotti). Scaricalo o copialo di nuovo.",
             "ディスクのファイルが不完全です。末尾の{0:0} MBが足りません（ダウンロードかコピーが途中で止まりました）。もう一度ダウンロードかコピーをしてください。",
             "디스크 파일이 완전하지 않습니다. 끝부분 {0:0} MB가 없습니다(다운로드나 복사가 중단됨). 다시 다운로드하거나 복사하세요." },
        ["Este arquivo está compactado (.zip, .7z ou .rar): extraia a ISO de dentro dele primeiro."] =
            new[] { "This file is an archive (.zip, .7z or .rar): extract the ISO from it first.",
                    "Ce fichier est une archive (.zip, .7z ou .rar) : extrayez d'abord l'ISO qu'il contient.",
                    "Diese Datei ist ein Archiv (.zip, .7z oder .rar): Entpacke zuerst die ISO daraus.",
                    "Este archivo está comprimido (.zip, .7z o .rar): extrae primero la ISO que contiene.",
                    "Questo file è un archivio (.zip, .7z o .rar): estrai prima la ISO che contiene.",
                    "このファイルは圧縮ファイル（.zip、.7z、.rar）です。先に中のISOを展開してください。",
                    "이 파일은 압축 파일(.zip, .7z, .rar)입니다. 먼저 안의 ISO를 풀어 주세요." },
        [
            "Imagem comprimida (RVZ, WIA, GCZ ou CISO). No Dolphin: botão direito no jogo › Converter arquivo › formato ISO; depois escolha o .iso gerado."
        ] =
            new[] {
                "Compressed image (RVZ, WIA, GCZ or CISO). In Dolphin: right-click the game › Convert File › format ISO; then choose the .iso it creates.",
                "Image compressée (RVZ, WIA, GCZ ou CISO). Dans Dolphin : clic droit sur le jeu › Convertir le fichier › format ISO ; puis choisissez le .iso créé.",
                "Komprimiertes Abbild (RVZ, WIA, GCZ oder CISO). In Dolphin: Rechtsklick auf das Spiel › Datei konvertieren › Format ISO; dann die erzeugte .iso wählen.",
                "Imagen comprimida (RVZ, WIA, GCZ o CISO). En Dolphin: clic derecho en el juego › Convertir archivo › formato ISO; luego elige el .iso generado.",
                "Immagine compressa (RVZ, WIA, GCZ o CISO). In Dolphin: clic destro sul gioco › Converti file › formato ISO; poi scegli il .iso creato.",
                "圧縮イメージです（RVZ、WIA、GCZ、CISO）。Dolphinでゲームを右クリック › ファイルを変換 › 形式ISO。作られた.isoを選んでください。",
                "압축된 이미지입니다(RVZ, WIA, GCZ, CISO). Dolphin에서 게임을 우클릭 › 파일 변환 › 형식 ISO로 바꾼 뒤 만들어진 .iso를 고르세요."
            },
        ["Este arquivo não é uma imagem de disco."] =
            new[] { "This file is not a disc image.", "Ce fichier n'est pas une image disque.",
                    "Diese Datei ist kein Disc-Abbild.", "Este archivo no es una imagen de disco.",
                    "Questo file non è un'immagine disco.", "このファイルはディスクイメージではありません。",
                    "이 파일은 디스크 이미지가 아닙니다." },
        ["Este é um disco de Wii, não de GameCube."] =
            new[] { "This is a Wii disc, not a GameCube one.", "C'est un disque Wii, pas GameCube.",
                    "Das ist eine Wii-Disc, keine GameCube-Disc.", "Este es un disco de Wii, no de GameCube.",
                    "Questo è un disco Wii, non GameCube.",
                    "これはWiiのディスクで、ゲームキューブのものではありません。",
                    "Wii 디스크입니다. 게임큐브 디스크가 아닙니다." },
        ["Este arquivo não é uma imagem de disco de GameCube."] =
            new[] { "This file is not a GameCube disc image.", "Ce fichier n'est pas une image disque GameCube.",
                    "Diese Datei ist kein GameCube-Disc-Abbild.", "Este archivo no es una imagen de disco de GameCube.",
                    "Questo file non è un'immagine disco GameCube.",
                    "このファイルはゲームキューブのディスクイメージではありません。",
                    "이 파일은 게임큐브 디스크 이미지가 아닙니다." },
        ["Este disco é de outro jogo ({0}). Escolha os discos de Metal Gear Solid: The Twin Snakes."] = new
        [] { "This disc is from another game ({0}). Choose the Metal Gear Solid: The Twin Snakes discs.",
             "Ce disque est d'un autre jeu ({0}). Choisissez les disques de Metal Gear Solid: The Twin Snakes.",
             "Diese Disc gehört zu einem anderen Spiel ({0}). Wähle die Discs von Metal Gear Solid: The Twin Snakes.",
             "Este disco es de otro juego ({0}). Elige los discos de Metal Gear Solid: The Twin Snakes.",
             "Questo disco è di un altro gioco ({0}). Scegli i dischi di Metal Gear Solid: The Twin Snakes.",
             "これは別のゲームのディスクです（{0}）。Metal Gear Solid: The Twin Snakesのディスクを選んでください。",
             "다른 게임의 디스크입니다({0}). Metal Gear Solid: The Twin Snakes 디스크를 고르세요." },
        [
            "O Disco {0} ({1}) não é o jogo original: o conteúdo foi alterado (tradução, patch ou mod) ou está danificado. Use um dump limpo dos seus próprios discos."
        ] =
            new[] {
                "Disc {0} ({1}) is not the original game: its content was changed (translation, patch or mod) or is damaged. Use a clean dump of your own discs.",
                "Le disque {0} ({1}) n'est pas le jeu d'origine : son contenu a été modifié (traduction, patch ou mod) ou est endommagé. Utilisez un dump propre de vos propres disques.",
                "Disc {0} ({1}) ist nicht das Originalspiel: Der Inhalt wurde verändert (Übersetzung, Patch oder Mod) oder ist beschädigt. Nutze einen sauberen Dump deiner eigenen Discs.",
                "El Disco {0} ({1}) no es el juego original: su contenido fue alterado (traducción, parche o mod) o está dañado. Usa un dump limpio de tus propios discos.",
                "Il Disco {0} ({1}) non è il gioco originale: il contenuto è stato modificato (traduzione, patch o mod) o è danneggiato. Usa un dump pulito dei tuoi dischi.",
                "ディスク{0}（{1}）はオリジナルのゲームではありません。内容が変更されているか（翻訳・パッチ・MOD）、壊れています。自分のディスクのきれいなダンプを使ってください。",
                "디스크 {0}({1})은(는) 원본 게임이 아닙니다. 내용이 바뀌었거나(번역, 패치, 모드) 손상되었습니다. 직접 가진 디스크의 깨끗한 덤프를 쓰세요."
            },
        ["(revisão {0} do disco; o instalador conhece a revisão 0)"] =
            new[] { "(disc revision {0}; the installer knows revision 0)",
                    "(révision {0} du disque ; l'installateur connaît la révision 0)",
                    "(Disc-Revision {0}; der Installer kennt Revision 0)",
                    "(revisión {0} del disco; el instalador conoce la revisión 0)",
                    "(revisione {0} del disco; l'installer conosce la revisione 0)",
                    "（ディスクのリビジョン{0}。インストーラーが知っているのはリビジョン0です）",
                    "(디스크 리비전 {0}, 설치 프로그램은 리비전 0만 압니다)" },
        ["Ordem dos discos trocada: escolha o Disco 1 e depois o Disco 2"] =
            new[] { "Discs swapped: choose Disc 1 and then Disc 2",
                    "Disques inversés : choisissez le disque 1 puis le disque 2",
                    "Discs vertauscht: Wähle Disc 1 und dann Disc 2",
                    "Discos invertidos: elige el Disco 1 y luego el Disco 2",
                    "Dischi invertiti: scegli il Disco 1 e poi il Disco 2",
                    "ディスクの順番が逆です。ディスク1、次にディスク2を選んでください",
                    "디스크 순서가 바뀌었습니다. 디스크 1, 그다음 디스크 2를 고르세요" },
        ["O Disco 1 é {0} e o Disco 2 é {1}: os dois precisam ser da mesma edição."] =
            new[] { "Disc 1 is {0} and Disc 2 is {1}: both must be from the same edition.",
                    "Le disque 1 est {0} et le disque 2 est {1} : les deux doivent être de la même édition.",
                    "Disc 1 ist {0} und Disc 2 ist {1}: Beide müssen aus derselben Edition sein.",
                    "El Disco 1 es {0} y el Disco 2 es {1}: los dos deben ser de la misma edición.",
                    "Il Disco 1 è {0} e il Disco 2 è {1}: devono essere della stessa edizione.",
                    "ディスク1は{0}、ディスク2は{1}です。2枚とも同じ版にしてください。",
                    "디스크 1은 {0}, 디스크 2는 {1}입니다. 두 장 모두 같은 판이어야 합니다." },
        ["Edição não suportada ({0})"] =
            new[] { "Edition not supported ({0})", "Édition non prise en charge ({0})",
                    "Edition nicht unterstützt ({0})", "Edición no compatible ({0})", "Edizione non supportata ({0})",
                    "対応していない版です（{0}）", "지원하지 않는 판입니다({0})" },
        ["Escolha a pasta de destino"] =
            new[] { "Choose the destination folder", "Choisissez le dossier de destination", "Wähle den Zielordner",
                    "Elige la carpeta de destino", "Scegli la cartella di destinazione",
                    "インストール先のフォルダーを選んでください", "설치할 폴더를 고르세요" },
        ["Falta uma parte dos dados do jogo: {0}. Copie-a de novo para a pasta \"pacotes\" ao lado do instalador."] =
            new[] { "A part of the game's data is missing: {0}. Copy it again to the \"pacotes\" folder next to the installer.",
                    "Il manque une partie des données du jeu : {0}. Copiez-la à nouveau dans le dossier « pacotes » à côté de l'installateur.",
                    "Ein Teil der Spieldaten fehlt: {0}. Kopiere ihn erneut in den Ordner „pacotes“ neben dem Installer.",
                    "Falta una parte de los datos del juego: {0}. Cópiala de nuevo en la carpeta «pacotes» junto al instalador.",
                    "Manca una parte dei dati del gioco: {0}. Copiala di nuovo nella cartella \"pacotes\" accanto all'installer.",
                    "ゲームデータの一部がありません：{0}。インストーラーの隣の「pacotes」フォルダーにもう一度コピーしてください。",
                    "게임 데이터의 일부가 없습니다: {0}. 설치 프로그램 옆의 \"pacotes\" 폴더에 다시 복사하세요." },
        ["O servidor não tem esta parte dos dados do jogo: {0} (HTTP {1}). Avise no GitHub; o que já foi baixado fica guardado."] =
            new[] { "The server does not have this part of the game's data: {0} (HTTP {1}). Tell us on GitHub; what was downloaded is kept.",
                    "Le serveur n'a pas cette partie des données du jeu : {0} (HTTP {1}). Signalez-le sur GitHub ; ce qui a été téléchargé est conservé.",
                    "Der Server hat diesen Teil der Spieldaten nicht: {0} (HTTP {1}). Melde es auf GitHub; bereits Heruntergeladenes bleibt erhalten.",
                    "El servidor no tiene esta parte de los datos del juego: {0} (HTTP {1}). Avisa en GitHub; lo descargado se conserva.",
                    "Il server non ha questa parte dei dati del gioco: {0} (HTTP {1}). Segnalalo su GitHub; ciò che è stato scaricato resta.",
                    "サーバーにゲームデータのこの部分がありません：{0}（HTTP {1}）。GitHubでお知らせください。ダウンロード済みのデータは残ります。",
                    "서버에 게임 데이터의 이 부분이 없습니다: {0} (HTTP {1}). GitHub에 알려 주세요. 이미 받은 데이터는 보관됩니다." },
        ["Os dados encontrados não são os desta versão do instalador. Nada foi instalado. Baixe o instalador mais novo no GitHub."] =
            new[] { "The data found is not the one for this version of the installer. Nothing was installed. Download the newest installer from GitHub.",
                    "Les données trouvées ne sont pas celles de cette version de l'installateur. Rien n'a été installé. Téléchargez le dernier installateur sur GitHub.",
                    "Die gefundenen Daten gehören nicht zu dieser Version des Installers. Es wurde nichts installiert. Lade den neuesten Installer von GitHub herunter.",
                    "Los datos encontrados no son los de esta versión del instalador. No se instaló nada. Descarga el instalador más nuevo en GitHub.",
                    "I dati trovati non sono quelli di questa versione dell'installer. Non è stato installato nulla. Scarica l'installer più recente da GitHub.",
                    "見つかったデータはこのバージョンのインストーラー用ではありません。何もインストールしていません。GitHubから最新のインストーラーをダウンロードしてください。",
                    "찾은 데이터가 이 버전의 설치 프로그램용이 아닙니다. 아무것도 설치하지 않았습니다. GitHub에서 최신 설치 프로그램을 받으세요." },
        ["Essa pasta tem uma versão mais nova ({0}). Escolha uma pasta nova."] =
            new[] { "That folder has a newer version ({0}). Choose a new folder.",
                    "Ce dossier contient une version plus récente ({0}). Choisissez un nouveau dossier.",
                    "Dieser Ordner enthält eine neuere Version ({0}). Wähle einen neuen Ordner.",
                    "Esa carpeta tiene una versión más nueva ({0}). Elige una carpeta nueva.",
                    "Quella cartella contiene una versione più recente ({0}). Scegli una cartella nuova.",
                    "そのフォルダーにはより新しいバージョン（{0}）があります。新しいフォルダーを選んでください。",
                    "그 폴더에는 더 새로운 버전({0})이 있습니다. 새 폴더를 고르세요." },
        ["Essa pasta tem a edição {0} e os discos são de outra edição. Escolha uma pasta nova."] =
            new[] { "That folder has the {0} edition and the discs are from another one. Choose a new folder.",
                    "Ce dossier contient l'édition {0} et les disques sont d'une autre édition. Choisissez un nouveau dossier.",
                    "Dieser Ordner enthält die Edition {0}, die Discs sind von einer anderen. Wähle einen neuen Ordner.",
                    "Esa carpeta tiene la edición {0} y los discos son de otra edición. Elige una carpeta nueva.",
                    "Quella cartella contiene l'edizione {0} e i dischi sono di un'altra edizione. Scegli una cartella nuova.",
                    "そのフォルダーは{0}版ですが、ディスクは別の版です。新しいフォルダーを選んでください。",
                    "그 폴더는 {0} 에디션이고 디스크는 다른 에디션입니다. 새 폴더를 고르세요." },
        ["Feche o jogo e o launcher dessa pasta antes de atualizar."] =
            new[] { "Close the game and the launcher in that folder before updating.",
                    "Fermez le jeu et le lanceur de ce dossier avant de mettre à jour.",
                    "Schließe das Spiel und den Launcher in diesem Ordner vor dem Aktualisieren.",
                    "Cierra el juego y el launcher de esa carpeta antes de actualizar.",
                    "Chiudi il gioco e il launcher di quella cartella prima di aggiornare.",
                    "更新する前に、そのフォルダーのゲームとランチャーを閉じてください。",
                    "업데이트하기 전에 그 폴더의 게임과 런처를 닫으세요." },
        ["Outro programa está usando a pasta {0} (um antivírus, talvez). Feche-o e tente de novo: o que foi baixado fica guardado."] =
            new[] { "Another program is using the folder {0} (an antivirus, perhaps). Close it and try again: what was downloaded is kept.",
                    "Un autre programme utilise le dossier {0} (un antivirus, peut-être). Fermez-le et réessayez : ce qui a été téléchargé est conservé.",
                    "Ein anderes Programm verwendet den Ordner {0} (vielleicht ein Virenscanner). Schließe es und versuche es erneut: Heruntergeladenes bleibt erhalten.",
                    "Otro programa está usando la carpeta {0} (quizá un antivirus). Ciérralo e inténtalo de nuevo: lo descargado se conserva.",
                    "Un altro programma sta usando la cartella {0} (forse un antivirus). Chiudilo e riprova: ciò che è stato scaricato resta.",
                    "ほかのプログラム（ウイルス対策ソフトなど）がフォルダー{0}を使用中です。閉じてからもう一度お試しください。ダウンロード済みのデータは残ります。",
                    "다른 프로그램(백신일 수 있음)이 {0} 폴더를 사용 중입니다. 닫고 다시 시도하세요. 이미 받은 데이터는 보관됩니다." },
        ["Versão instalada: saves e ajustes vão junto; a antiga fica guardada ao lado."] =
            new[] { "Installed version: saves and settings go along; the old one is kept beside it.",
                    "Version installée : sauvegardes et réglages suivent ; l'ancienne reste à côté.",
                    "Installierte Version: Spielstände und Einstellungen kommen mit; die alte bleibt daneben.",
                    "Versión instalada: partidas y ajustes van con ella; la antigua queda guardada al lado.",
                    "Versione installata: salvataggi e impostazioni la seguono; la vecchia resta accanto.",
                    "インストール済みのバージョン：セーブと設定を引き継ぎ、旧版は隣に残します。",
                    "설치된 버전: 세이브와 설정을 함께 옮기고, 이전 버전은 옆에 보관합니다." },
        ["ATUALIZAR  ›"] = new[] { "UPDATE  ›", "METTRE À JOUR  ›", "AKTUALISIEREN  ›", "ACTUALIZAR  ›", "AGGIORNA  ›", "更新  ›", "업데이트  ›" },
        ["A versão anterior ficou guardada em {0}. Nada foi apagado."] =
            new[] { "The previous version was kept in {0}. Nothing was deleted.", "L'ancienne version a été conservée dans {0}. Rien n'a été supprimé.",
                    "Die vorherige Version liegt in {0}. Es wurde nichts gelöscht.", "La versión anterior quedó guardada en {0}. No se borró nada.",
                    "La versione precedente è stata conservata in {0}. Non è stato eliminato nulla.",
                    "以前のバージョンは{0}に残しました。何も削除していません。", "이전 버전은 {0}에 보관했습니다. 아무것도 지우지 않았습니다." },
        ["Fora desta instalação, porque não são distribuídos: {0}"] =
            new[] { "Not in this install, because they are not distributed: {0}", "Absents de cette installation, car non distribués : {0}",
                    "Nicht in dieser Installation, da nicht verteilt: {0}", "Fuera de esta instalación, porque no se distribuyen: {0}",
                    "Non in questa installazione, perché non distribuiti: {0}", "配布していないため、このインストールに含まれないもの：{0}",
                    "배포하지 않아 이 설치에 없는 항목: {0}" },
        ["Escolha uma pasta nova: nada existente é sobrescrito (os saves ficam seguros)"] =
            new[] {
                "Choose a new folder: nothing that exists is overwritten (your saves stay safe)",
                "Choisissez un nouveau dossier : rien d'existant n'est écrasé (vos sauvegardes restent en sécurité)",
                "Wähle einen neuen Ordner: Nichts Vorhandenes wird überschrieben (deine Spielstände bleiben sicher)",
                "Elige una carpeta nueva: no se sobrescribe nada existente (tus partidas quedan a salvo)",
                "Scegli una cartella nuova: niente di esistente viene sovrascritto (i salvataggi restano al sicuro)",
                "新しいフォルダーを選んでください。既存のものは上書きしません（セーブは安全です）",
                "새 폴더를 고르세요. 기존 것은 덮어쓰지 않습니다(세이브는 안전합니다)"
            },
        ["Espaço insuficiente em {0}: precisa de {1:0.0} GB"] =
            new[] { "Not enough space on {0}: {1:0.0} GB needed", "Espace insuffisant sur {0} : {1:0.0} Go nécessaires",
                    "Nicht genug Platz auf {0}: {1:0.0} GB nötig",
                    "Espacio insuficiente en {0}: se necesitan {1:0.0} GB",
                    "Spazio insufficiente su {0}: servono {1:0.0} GB", "{0}の空き容量が足りません。{1:0.0} GB必要です",
                    "{0}에 공간이 부족합니다. {1:0.0} GB가 필요합니다" },
        ["Conferindo o conteúdo do Disco 1"] =
            new[] { "Checking the content of Disc 1", "Vérification du contenu du disque 1",
                    "Inhalt von Disc 1 wird geprüft", "Comprobando el contenido del Disco 1",
                    "Verifica del contenuto del Disco 1", "ディスク1の内容を確認中", "디스크 1 내용 확인 중" },
        ["Conferindo o conteúdo do Disco 2"] =
            new[] { "Checking the content of Disc 2", "Vérification du contenu du disque 2",
                    "Inhalt von Disc 2 wird geprüft", "Comprobando el contenido del Disco 2",
                    "Verifica del contenuto del Disco 2", "ディスク2の内容を確認中", "디스크 2 내용 확인 중" },
        ["Pacote incompleto"] =
            new[] { "Incomplete package", "Paquet incomplet", "Unvollständiges Paket", "Paquete incompleto",
                    "Pacchetto incompleto", "パッケージが不完全です", "패키지가 완전하지 않습니다" },
        [
            "Arquivo do instalador corrompido ou faltando: {0}. Extraia o zip de novo (download incompleto, ou o antivírus apagou algo)."
        ] =
            new[] {
                "Installer file damaged or missing: {0}. Extract the zip again (incomplete download, or the antivirus removed something).",
                "Fichier de l'installateur endommagé ou manquant : {0}. Extrayez à nouveau le zip (téléchargement incomplet, ou l'antivirus a supprimé quelque chose).",
                "Installer-Datei beschädigt oder fehlt: {0}. Entpacke das Zip erneut (unvollständiger Download, oder der Virenscanner hat etwas entfernt).",
                "Archivo del instalador dañado o ausente: {0}. Extrae el zip de nuevo (descarga incompleta, o el antivirus borró algo).",
                "File dell'installer danneggiato o mancante: {0}. Estrai di nuovo lo zip (download incompleto, o l'antivirus ha rimosso qualcosa).",
                "インストーラーのファイルが壊れているか、ありません：{0}。zipをもう一度展開してください（ダウンロードが不完全か、ウイルス対策ソフトが削除しました）。",
                "설치 프로그램 파일이 손상되었거나 없습니다: {0}. zip을 다시 풀어 주세요(다운로드가 덜 되었거나 백신이 무언가를 지웠습니다)."
            },
        ["O jogo já está aberto"] =
            new[] { "The game is already open", "Le jeu est déjà ouvert", "Das Spiel ist bereits geöffnet",
                    "El juego ya está abierto", "Il gioco è già aperto", "ゲームはすでに起動しています",
                    "게임이 이미 실행 중입니다" },
        ["Pasta LICENCAS não encontrada"] =
            new[] { "LICENCAS folder not found", "Dossier LICENCAS introuvable", "Ordner LICENCAS nicht gefunden",
                    "No se encontró la carpeta LICENCAS", "Cartella LICENCAS non trovata",
                    "LICENCASフォルダーが見つかりません", "LICENCAS 폴더를 찾을 수 없습니다" },
        [
            "Sem permissão para gravar nessa pasta. Escolha uma pasta sua, por exemplo C:\\Jogos (Arquivos de Programas e a raiz do C: pedem administrador)."
        ] = new[] { "No permission to write to that folder. Choose a folder of your own, for example C:\\Games (Program Files and the root of C: need administrator).", "Pas d'autorisation d'écrire dans ce dossier. Choisissez un dossier à vous, par exemple C:\\Jeux (Program Files et la racine de C: demandent l'administrateur).", "Keine Schreibrechte für diesen Ordner. Wähle einen eigenen Ordner, z. B. C:\\Spiele (Programme und das Stammverzeichnis von C: brauchen Administratorrechte).", "Sin permiso para escribir en esa carpeta. Elige una carpeta tuya, por ejemplo C:\\Juegos (Archivos de programa y la raíz de C: piden administrador).",
                    "Nessun permesso di scrittura in quella cartella. Scegli una tua cartella, per esempio C:\\Giochi (Programmi e la radice di C: richiedono l'amministratore).",
                    "そのフォルダーに書き込む権限がありません。自分のフォルダー（例 C:\\Games）を選んでください（Program FilesやC:の直下は管理者が必要です）。",
                    "그 폴더에 쓸 권한이 없습니다. 내 폴더를 고르세요. 예: C:\\Games (Program Files와 C: 루트는 관리자 권한이 필요합니다)." },
        ["O caminho é longo demais para o Windows. Escolha uma pasta mais curta, por exemplo C:\\Jogos."] =
            new[] {
                "The path is too long for Windows. Choose a shorter folder, for example C:\\Games.",
                "Le chemin est trop long pour Windows. Choisissez un dossier plus court, par exemple C:\\Jeux.",
                "Der Pfad ist für Windows zu lang. Wähle einen kürzeren Ordner, z. B. C:\\Spiele.",
                "La ruta es demasiado larga para Windows. Elige una carpeta más corta, por ejemplo C:\\Juegos.",
                "Il percorso è troppo lungo per Windows. Scegli una cartella più corta, per esempio C:\\Giochi.",
                "パスがWindowsには長すぎます。短いフォルダー（例 C:\\Games）を選んでください。",
                "경로가 Windows에서 쓰기에 너무 깁니다. 더 짧은 폴더를 고르세요. 예: C:\\Games."
            },
        [
            "Sem conexão para baixar os dados do jogo ({0}). Confira a internet, o firewall ou o antivírus e tente de novo: o download continua de onde parou."
        ] =
            new[] {
                "No connection to download the game data ({0}). Check the internet, the firewall or the antivirus and try again: the download resumes where it stopped.",
                "Pas de connexion pour télécharger les données du jeu ({0}). Vérifiez Internet, le pare-feu ou l'antivirus et réessayez : le téléchargement reprend où il s'est arrêté.",
                "Keine Verbindung zum Herunterladen der Spieldaten ({0}). Prüfe Internet, Firewall oder Virenscanner und versuche es erneut: Der Download setzt dort fort, wo er stoppte.",
                "Sin conexión para descargar los datos del juego ({0}). Revisa internet, el firewall o el antivirus e inténtalo de nuevo: la descarga sigue donde se quedó.",
                "Nessuna connessione per scaricare i dati del gioco ({0}). Controlla internet, il firewall o l'antivirus e riprova: il download riprende da dove si è fermato.",
                "ゲームデータをダウンロードする接続がありません（{0}）。インターネット、ファイアウォール、ウイルス対策ソフトを確認してやり直してください。ダウンロードは止まった所から続きます。",
                "게임 데이터를 받을 연결이 없습니다({0}). 인터넷, 방화벽, 백신을 확인하고 다시 시도하세요. 다운로드는 멈춘 곳부터 이어집니다."
            },
        ["Um arquivo não foi encontrado (pendrive ou HD removido, ou o arquivo foi movido). Confira e tente de novo."] =
            new
        [] { "A file was not found (USB drive or disk removed, or the file was moved). Check and try again.",
             "Un fichier est introuvable (clé USB ou disque retiré, ou fichier déplacé). Vérifiez et réessayez.",
             "Eine Datei wurde nicht gefunden (USB-Stick oder Laufwerk entfernt, oder Datei verschoben). Prüfe es und versuche es erneut.",
             "No se encontró un archivo (pendrive o disco quitado, o el archivo se movió). Revisa e inténtalo de nuevo.",
             "Un file non è stato trovato (chiavetta o disco rimosso, o file spostato). Controlla e riprova.",
             "ファイルが見つかりません（USBメモリやディスクが外されたか、ファイルが移動されました）。確認してやり直してください。",
             "파일을 찾을 수 없습니다(USB나 디스크가 빠졌거나 파일이 옮겨졌습니다). 확인하고 다시 시도하세요." },
        ["Um arquivo está em uso por outro programa (o Dolphin com o disco aberto?). Feche-o e tente de novo."] = new
        [] { "A file is in use by another program (Dolphin with the disc open?). Close it and try again.",
             "Un fichier est utilisé par un autre programme (Dolphin avec le disque ouvert ?). Fermez-le et réessayez.",
             "Eine Datei wird von einem anderen Programm benutzt (Dolphin mit geöffneter Disc?). Schließe es und versuche es erneut.",
             "Un archivo está en uso por otro programa (¿Dolphin con el disco abierto?). Ciérralo e inténtalo de nuevo.",
             "Un file è usato da un altro programma (Dolphin con il disco aperto?). Chiudilo e riprova.",
             "ファイルが別のプログラムで使用中です（Dolphinでディスクを開いていませんか？）。閉じてやり直してください。",
             "다른 프로그램이 파일을 쓰고 있습니다(Dolphin에서 디스크를 열어 두었나요?). 닫고 다시 시도하세요." },
        [
            "Erro de leitura no disco onde está o arquivo (setor danificado ou pendrive/HD com defeito). Copie a ISO para outro disco e tente de novo."
        ] =
            new[] {
                "Read error on the drive holding the file (bad sector or faulty USB drive/disk). Copy the ISO to another drive and try again.",
                "Erreur de lecture sur le disque qui contient le fichier (secteur défectueux ou clé/disque en panne). Copiez l'ISO sur un autre disque et réessayez.",
                "Lesefehler auf dem Laufwerk mit der Datei (defekter Sektor oder defekter Stick/Datenträger). Kopiere die ISO auf ein anderes Laufwerk und versuche es erneut.",
                "Error de lectura en el disco donde está el archivo (sector dañado o pendrive/disco defectuoso). Copia la ISO a otro disco e inténtalo de nuevo.",
                "Errore di lettura sul disco che contiene il file (settore danneggiato o chiavetta/disco difettoso). Copia la ISO su un altro disco e riprova.",
                "ファイルがあるドライブで読み込みエラーです（不良セクターか、USBメモリ/ディスクの故障）。ISOを別のドライブにコピーしてやり直してください。",
                "파일이 있는 드라이브에서 읽기 오류가 났습니다(배드 섹터나 USB/디스크 고장). ISO를 다른 드라이브로 복사하고 다시 시도하세요."
            },
        ["O disco de destino encheu durante a instalação. Libere espaço e tente de novo."] =
            new[] { "The destination drive filled up during installation. Free some space and try again.",
                    "Le disque de destination s'est rempli pendant l'installation. Libérez de l'espace et réessayez.",
                    "Das Ziellaufwerk wurde während der Installation voll. Gib Platz frei und versuche es erneut.",
                    "El disco de destino se llenó durante la instalación. Libera espacio e inténtalo de nuevo.",
                    "Il disco di destinazione si è riempito durante l'installazione. Libera spazio e riprova.",
                    "インストール中にインストール先のドライブがいっぱいになりました。空きを作ってやり直してください。",
                    "설치 중에 대상 드라이브가 가득 찼습니다. 공간을 비우고 다시 시도하세요." },
        ["A unidade não está pronta (pendrive ou HD externo desconectado?)."] =
            new[] { "The drive is not ready (USB drive or external disk disconnected?).",
                    "Le lecteur n'est pas prêt (clé USB ou disque externe déconnecté ?).",
                    "Das Laufwerk ist nicht bereit (USB-Stick oder externe Festplatte getrennt?).",
                    "La unidad no está lista (¿pendrive o disco externo desconectado?).",
                    "L'unità non è pronta (chiavetta o disco esterno scollegato?).",
                    "ドライブの準備ができていません（USBメモリや外付けディスクが外れていませんか？）。",
                    "드라이브가 준비되지 않았습니다(USB나 외장 디스크가 빠졌나요?)." },
        [
            "A ISO está na nuvem (OneDrive) e não foi baixada. Clique nela com o botão direito › Sempre manter neste dispositivo, ou copie-a para uma pasta local."
        ] = new[] { "The ISO is in the cloud (OneDrive) and was not downloaded. Right-click it › Always keep on this device, or copy it to a local folder.", "L'ISO est dans le cloud (OneDrive) et n'a pas été téléchargée. Clic droit dessus › Toujours conserver sur cet appareil, ou copiez-la dans un dossier local.", "Die ISO liegt in der Cloud (OneDrive) und wurde nicht heruntergeladen. Rechtsklick › Immer auf diesem Gerät beibehalten, oder kopiere sie in einen lokalen Ordner.", "La ISO está en la nube (OneDrive) y no se descargó. Clic derecho › Mantener siempre en este dispositivo, o cópiala a una carpeta local.", "La ISO è nel cloud (OneDrive) e non è stata scaricata. Clic destro › Mantieni sempre su questo dispositivo, o copiala in una cartella locale.",
                    "ISOがクラウド（OneDrive）にあり、ダウンロードされていません。右クリック › 常にこのデバイス上に保持する、またはローカルのフォルダーにコピーしてください。",
                    "ISO가 클라우드(OneDrive)에 있고 내려받지 않았습니다. 우클릭 › 항상 이 장치에 유지, 또는 로컬 폴더로 복사하세요." },
        ["O arquivo {0} do seu disco não é o esperado"] =
            new[] { "The file {0} on your disc is not the expected one",
                    "Le fichier {0} de votre disque n'est pas celui attendu",
                    "Die Datei {0} auf deiner Disc ist nicht die erwartete",
                    "El archivo {0} de tu disco no es el esperado", "Il file {0} del tuo disco non è quello atteso",
                    "ディスクのファイル{0}が想定と違います", "디스크의 파일 {0}이(가) 예상과 다릅니다" },
        ["Download corrompido: "] =
            new[] { "Download damaged (try again): ", "Téléchargement endommagé (réessayez) : ",
                    "Download beschädigt (erneut versuchen): ", "Descarga dañada (inténtalo de nuevo): ",
                    "Download danneggiato (riprova): ", "ダウンロードが壊れています（やり直してください）：",
                    "다운로드가 손상되었습니다(다시 시도하세요): " },
        ["Pacote local corrompido: "] =
            new[] { "Local package damaged: ", "Paquet local endommagé : ", "Lokales Paket beschädigt: ",
                    "Paquete local dañado: ", "Pacchetto locale danneggiato: ", "ローカルのパッケージが壊れています：",
                    "로컬 패키지가 손상되었습니다: " },
        ["Falha ao descompactar "] = new[] { "Failed to unpack ", "Échec de la décompression de ",
                                             "Entpacken fehlgeschlagen: ", "Error al descomprimir ",
                                             "Estrazione non riuscita: ", "展開に失敗しました：", "압축 해제 실패: " },
        ["Montagem conferida falhou: "] =
            new[] { "Checked build failed: ", "Échec de l'assemblage vérifié : ", "Geprüfter Aufbau fehlgeschlagen: ",
                    "Falló el montaje verificado: ", "Assemblaggio verificato non riuscito: ",
                    "検証付きの組み立てに失敗しました：", "확인된 조립에 실패했습니다: " },
        ["Manifesto de dados inválido"] =
            new[] { "Invalid data manifest", "Manifeste de données invalide", "Ungültiges Datenmanifest",
                    "Manifiesto de datos no válido", "Manifesto dei dati non valido", "データの目録が不正です",
                    "데이터 목록이 올바르지 않습니다" },
        ["atualização recusada: arquivo sem endereço do GitHub ou sem SHA-256 ({0})"] =
            new[] { "update refused: file without a GitHub address or SHA-256 ({0})",
                    "mise à jour refusée : fichier sans adresse GitHub ou sans SHA-256 ({0})",
                    "Update abgelehnt: Datei ohne GitHub-Adresse oder SHA-256 ({0})",
                    "actualización rechazada: archivo sin dirección de GitHub o sin SHA-256 ({0})",
                    "aggiornamento rifiutato: file senza indirizzo GitHub o senza SHA-256 ({0})",
                    "更新を拒否：GitHubのアドレスかSHA-256がないファイル（{0}）",
                    "업데이트 거부: GitHub 주소나 SHA-256이 없는 파일({0})" },
        ["atualização desfeita: {0} chegou diferente do esperado (tamanho ou SHA-256)"] =
            new[] { "update undone: {0} arrived different from expected (size or SHA-256)",
                    "mise à jour annulée : {0} est arrivé différent de l'attendu (taille ou SHA-256)",
                    "Update rückgängig: {0} kam anders als erwartet an (Größe oder SHA-256)",
                    "actualización deshecha: {0} llegó distinto de lo esperado (tamaño o SHA-256)",
                    "aggiornamento annullato: {0} è arrivato diverso dal previsto (dimensione o SHA-256)",
                    "更新を取り消し：{0}が想定と違う状態で届きました（サイズかSHA-256）",
                    "업데이트 취소: {0}이(가) 예상과 다르게 도착했습니다(크기 또는 SHA-256)" },
        ["atualização desfeita, nada mudou: "] =
            new[] { "update undone, nothing changed: ", "mise à jour annulée, rien n'a changé : ",
                    "Update rückgängig, nichts geändert: ", "actualización deshecha, nada cambió: ",
                    "aggiornamento annullato, nulla è cambiato: ", "更新を取り消し、何も変わっていません：",
                    "업데이트 취소, 바뀐 것 없음: " },
        ["Faltando: "] =
            new[] { "Missing: ", "Manquant : ", "Fehlt: ", "Falta: ", "Mancante: ", "見つかりません：", "없음: " },
        ["Instalação inválida"] =
            new[] { "Invalid installation", "Installation invalide", "Ungültige Installation", "Instalación no válida",
                    "Installazione non valida", "インストールが不正です", "설치가 올바르지 않습니다" },
        ["atualização não aplicada: "] =
            new[] { "update not applied: ", "mise à jour non appliquée : ", "Update nicht angewendet: ",
                    "actualización no aplicada: ", "aggiornamento non applicato: ", "更新は適用されませんでした：",
                    "업데이트가 적용되지 않음: " },
        // FILES: the Spanish dub's missing lines from the player's own disc (SpanishVoices.cs)
        ["FALAS DO OTACON EM ESPANHOL"] =
            new[] { "OTACON'S LINES IN SPANISH",
                    "RÉPLIQUES D'OTACON EN ESPAGNOL",
                    "OTACONS ZEILEN AUF SPANISCH",
                    "DIÁLOGOS DE OTACON EN ESPAÑOL",
                    "BATTUTE DI OTACON IN SPAGNOLO",
                    "オタコンのスペイン語音声",
                    "오타콘 스페인어 대사" },
        ["OTACON EM ESPANHOL: PRONTO"] =
            new[] { "OTACON IN SPANISH: READY",
                    "OTACON EN ESPAGNOL : PRÊT",
                    "OTACON AUF SPANISCH: FERTIG",
                    "OTACON EN ESPAÑOL: LISTO",
                    "OTACON IN SPAGNOLO: PRONTO",
                    "オタコンのスペイン語音声：完了",
                    "오타콘 스페인어 대사: 완료" },
        ["A dublagem espanhola deixa 10 falas do Otacon em inglês. Com a imagem (.cue ou .bin) do seu disco 1 espanhol do Metal Gear Solid de PlayStation, o launcher completa."] =
            new[] { "The Spanish dub leaves 10 of Otacon's lines in English. With the image (.cue or .bin) of your Spanish disc 1 of Metal Gear Solid for PlayStation, the launcher completes it.",
                    "Le doublage espagnol laisse 10 répliques d'Otacon en anglais. Avec l'image (.cue ou .bin) de votre disque 1 espagnol de Metal Gear Solid sur PlayStation, le launcher le complète.",
                    "Die spanische Synchro lässt 10 Zeilen von Otacon auf Englisch. Mit dem Abbild (.cue oder .bin) deiner spanischen Disc 1 von Metal Gear Solid für PlayStation ergänzt der Launcher sie.",
                    "El doblaje español deja 10 frases de Otacon en inglés. Con la imagen (.cue o .bin) de tu disco 1 español de Metal Gear Solid de PlayStation, el launcher lo completa.",
                    "Il doppiaggio spagnolo lascia 10 battute di Otacon in inglese. Con l'immagine (.cue o .bin) del tuo disco 1 spagnolo di Metal Gear Solid per PlayStation, il launcher lo completa.",
                    "スペイン語吹替ではオタコンの10のセリフが英語のままです。お持ちのPlayStation版「Metal Gear Solid」スペイン版ディスク1のイメージ（.cueか.bin）があれば、ランチャーが補完します。",
                    "스페인어 더빙에는 오타콘의 대사 10개가 영어로 남아 있습니다. 가지고 있는 PlayStation용 Metal Gear Solid 스페인판 디스크 1 이미지(.cue 또는 .bin)로 런처가 채워 넣습니다." },
        ["Escolha o disco 1 espanhol (SLES-01734)"] =
            new[] { "Choose the Spanish disc 1 (SLES-01734)",
                    "Choisissez le disque 1 espagnol (SLES-01734)",
                    "Spanische Disc 1 wählen (SLES-01734)",
                    "Elige el disco 1 español (SLES-01734)",
                    "Scegli il disco 1 spagnolo (SLES-01734)",
                    "スペイン版ディスク1を選択（SLES-01734）",
                    "스페인판 디스크 1 선택 (SLES-01734)" },
        ["Imagem de disco de PlayStation"] =
            new[] { "PlayStation disc image",
                    "Image de disque PlayStation",
                    "PlayStation-Disc-Abbild",
                    "Imagen de disco de PlayStation",
                    "Immagine disco PlayStation",
                    "PlayStationのディスクイメージ",
                    "PlayStation 디스크 이미지" },
        ["Feche o jogo antes de importar as falas."] =
            new[] { "Close the game before importing the lines.",
                    "Fermez le jeu avant d'importer les répliques.",
                    "Schließe das Spiel, bevor du die Zeilen importierst.",
                    "Cierra el juego antes de importar los diálogos.",
                    "Chiudi il gioco prima di importare le battute.",
                    "音声をインポートする前にゲームを終了してください。",
                    "대사를 가져오기 전에 게임을 종료하세요." },
        ["Montando as falas: {0}%"] =
            new[] { "Making the lines: {0}%",
                    "Préparation des répliques : {0} %",
                    "Zeilen werden erstellt: {0} %",
                    "Preparando los diálogos: {0} %",
                    "Preparazione delle battute: {0}%",
                    "音声を作成中：{0}%",
                    "대사 만드는 중: {0}%" },
        ["Falas prontas. No jogo, em ÁUDIO > VOZES, escolha ESPANHOL (PSX)."] =
            new[] { "Lines ready. In the game, under AUDIO > VOICES, choose SPANISH (PSX).",
                    "Répliques prêtes. Dans le jeu, sous AUDIO > VOIX, choisissez ESPAGNOL (PSX).",
                    "Zeilen fertig. Wähle im Spiel unter AUDIO > STIMMEN die Option SPANISCH (PSX).",
                    "Diálogos listos. En el juego, en AUDIO > VOCES, elige ESPAÑOL (PSX).",
                    "Battute pronte. Nel gioco, in AUDIO > VOCI, scegli SPAGNOLO (PSX).",
                    "音声の準備ができました。ゲーム内の「サウンド」>「音声」で「スペイン語（PSX）」を選んでください。",
                    "대사가 준비되었습니다. 게임의 사운드 > 음성에서 스페인어(PSX)를 선택하세요." },
        ["Esse arquivo não é a imagem completa (.bin) de um disco de PlayStation."] =
            new[] { "That file is not the full image (.bin) of a PlayStation disc.",
                    "Ce fichier n'est pas l'image complète (.bin) d'un disque PlayStation.",
                    "Diese Datei ist kein vollständiges Abbild (.bin) einer PlayStation-Disc.",
                    "Ese archivo no es la imagen completa (.bin) de un disco de PlayStation.",
                    "Questo file non è l'immagine completa (.bin) di un disco PlayStation.",
                    "このファイルはPlayStationディスクの完全なイメージ（.bin）ではありません。",
                    "이 파일은 PlayStation 디스크의 전체 이미지(.bin)가 아닙니다." },
        ["Esse não é o disco 1 da edição espanhola do Metal Gear Solid (SLES-01734)."] =
            new[] { "That is not disc 1 of the Spanish edition of Metal Gear Solid (SLES-01734).",
                    "Ce n'est pas le disque 1 de l'édition espagnole de Metal Gear Solid (SLES-01734).",
                    "Das ist nicht Disc 1 der spanischen Ausgabe von Metal Gear Solid (SLES-01734).",
                    "Ese no es el disco 1 de la edición española de Metal Gear Solid (SLES-01734).",
                    "Questo non è il disco 1 dell'edizione spagnola di Metal Gear Solid (SLES-01734).",
                    "Metal Gear Solidスペイン版のディスク1（SLES-01734）ではありません。",
                    "Metal Gear Solid 스페인판 디스크 1(SLES-01734)이 아닙니다." },
        ["Esse é o disco 2: as falas estão no disco 1 (SLES-01734)."] =
            new[] { "That is disc 2: the lines are on disc 1 (SLES-01734).",
                    "C'est le disque 2 : les répliques sont sur le disque 1 (SLES-01734).",
                    "Das ist Disc 2: Die Zeilen sind auf Disc 1 (SLES-01734).",
                    "Ese es el disco 2: los diálogos están en el disco 1 (SLES-01734).",
                    "Questo è il disco 2: le battute sono nel disco 1 (SLES-01734).",
                    "これはディスク2です。音声はディスク1（SLES-01734）にあります。",
                    "디스크 2입니다. 대사는 디스크 1(SLES-01734)에 있습니다." },
        ["A imagem do disco está danificada: o áudio das falas não confere."] =
            new[] { "The disc image is damaged: the lines' sound does not match.",
                    "L'image du disque est endommagée : le son des répliques ne correspond pas.",
                    "Das Disc-Abbild ist beschädigt: Der Ton der Zeilen stimmt nicht.",
                    "La imagen del disco está dañada: el audio de los diálogos no coincide.",
                    "L'immagine del disco è danneggiata: l'audio delle battute non corrisponde.",
                    "ディスクイメージが破損しています：音声が一致しません。",
                    "디스크 이미지가 손상되었습니다: 대사의 소리가 일치하지 않습니다." },
        ["A dublagem espanhola (voice-es) não está nesta instalação."] =
            new[] { "The Spanish dub (voice-es) is not in this installation.",
                    "Le doublage espagnol (voice-es) n'est pas dans cette installation.",
                    "Die spanische Synchro (voice-es) ist nicht in dieser Installation.",
                    "El doblaje español (voice-es) no está en esta instalación.",
                    "Il doppiaggio spagnolo (voice-es) non è in questa installazione.",
                    "スペイン語吹替（voice-es）がこのインストールにありません。",
                    "이 설치에 스페인어 더빙(voice-es)이 없습니다." },
        ["Só a edição europeia usa a dublagem espanhola nas cenas."] =
            new[] { "Only the European edition uses the Spanish dub in the cutscenes.",
                    "Seule l'édition européenne utilise le doublage espagnol dans les cinématiques.",
                    "Nur die europäische Ausgabe nutzt die spanische Synchro in den Zwischensequenzen.",
                    "Solo la edición europea usa el doblaje español en las escenas.",
                    "Solo l'edizione europea usa il doppiaggio spagnolo nelle scene.",
                    "ムービーでスペイン語吹替を使うのは欧州版だけです。",
                    "컷신에서 스페인어 더빙을 쓰는 것은 유럽판뿐입니다." },
        ["As falas não puderam ser montadas; nada foi mudado."] =
            new[] { "The lines could not be made; nothing was changed.",
                    "Les répliques n'ont pas pu être créées ; rien n'a été modifié.",
                    "Die Zeilen konnten nicht erstellt werden; nichts wurde geändert.",
                    "No se pudieron preparar los diálogos; no se cambió nada.",
                    "Non è stato possibile creare le battute; nulla è stato modificato.",
                    "音声を作成できませんでした。何も変更されていません。",
                    "대사를 만들 수 없었습니다. 바뀐 것은 없습니다." },
        // FILES: fan dubs (FanDub.cs)
        ["INSTALAR FANDUB"] =
            new[] { "INSTALL FAN DUB",
                    "INSTALLER UN FANDUB",
                    "FANDUB INSTALLIEREN",
                    "INSTALAR FANDUB",
                    "INSTALLA FANDUB",
                    "ファン吹替を入れる",
                    "팬 더빙 설치" },
        ["FANDUB: ATIVADO"] =
            new[] { "FAN DUB: ON",
                    "FANDUB : ACTIVÉ",
                    "FANDUB: AN",
                    "FANDUB: ACTIVADO",
                    "FANDUB: ATTIVO",
                    "ファン吹替：オン",
                    "팬 더빙: 켜짐" },
        ["FANDUB: DESATIVADO"] =
            new[] { "FAN DUB: OFF",
                    "FANDUB : DÉSACTIVÉ",
                    "FANDUB: AUS",
                    "FANDUB: DESACTIVADO",
                    "FANDUB: DISATTIVATO",
                    "ファン吹替：オフ",
                    "팬 더빙: 꺼짐" },
        ["Escolha o pacote do fandub"] =
            new[] { "Choose the fan dub's package",
                    "Choisissez le paquet du fandub",
                    "Fandub-Paket wählen",
                    "Elige el paquete del fandub",
                    "Scegli il pacchetto del fandub",
                    "ファン吹替のパッケージを選択",
                    "팬 더빙 패키지 선택" },
        ["Pacote de fandub"] =
            new[] { "Fan dub package",
                    "Paquet de fandub",
                    "Fandub-Paket",
                    "Paquete de fandub",
                    "Pacchetto fandub",
                    "ファン吹替パッケージ",
                    "팬 더빙 패키지" },
        ["Ativar"] =
            new[] { "Turn on",
                    "Activer",
                    "Einschalten",
                    "Activar",
                    "Attiva",
                    "オンにする",
                    "켜기" },
        ["Desativar"] =
            new[] { "Turn off",
                    "Désactiver",
                    "Ausschalten",
                    "Desactivar",
                    "Disattiva",
                    "オフにする",
                    "끄기" },
        ["Remover"] =
            new[] { "Remove",
                    "Supprimer",
                    "Entfernen",
                    "Quitar",
                    "Rimuovi",
                    "削除",
                    "제거" },
        ["Fandub desativado: as vozes de antes voltaram."] =
            new[] { "Fan dub off: the voices from before are back.",
                    "Fandub désactivé : les voix d'avant sont de retour.",
                    "Fandub aus: Die vorherigen Stimmen sind zurück.",
                    "Fandub desactivado: han vuelto las voces de antes.",
                    "Fandub disattivato: sono tornate le voci di prima.",
                    "ファン吹替をオフにしました。元の音声に戻ります。",
                    "팬 더빙을 껐습니다. 이전 음성으로 돌아갑니다." },
        ["Fandub removido: as vozes de antes voltaram."] =
            new[] { "Fan dub removed: the voices from before are back.",
                    "Fandub supprimé : les voix d'avant sont de retour.",
                    "Fandub entfernt: Die vorherigen Stimmen sind zurück.",
                    "Fandub quitado: han vuelto las voces de antes.",
                    "Fandub rimosso: sono tornate le voci di prima.",
                    "ファン吹替を削除しました。元の音声に戻ります。",
                    "팬 더빙을 제거했습니다. 이전 음성으로 돌아갑니다." },
        ["Fandub ativado: {0}. Vale com o jogo em {1}."] =
            new[] { "Fan dub on: {0}. It plays with the game in {1}.",
                    "Fandub activé : {0}. Il s'applique avec le jeu en {1}.",
                    "Fandub an: {0}. Gilt mit dem Spiel auf {1}.",
                    "Fandub activado: {0}. Funciona con el juego en {1}.",
                    "Fandub attivo: {0}. Vale con il gioco in {1}.",
                    "ファン吹替オン：{0}。ゲームの言語が{1}のときに有効です。",
                    "팬 더빙 켜짐: {0}. 게임 언어가 {1}일 때 적용됩니다." },
        ["Feche o jogo antes de mudar o fandub."] =
            new[] { "Close the game before changing the fan dub.",
                    "Fermez le jeu avant de changer le fandub.",
                    "Schließe das Spiel, bevor du den Fandub änderst.",
                    "Cierra el juego antes de cambiar el fandub.",
                    "Chiudi il gioco prima di cambiare il fandub.",
                    "ファン吹替を変更する前にゲームを終了してください。",
                    "팬 더빙을 바꾸기 전에 게임을 종료하세요." },
        ["Preparando o fandub: {0}%"] =
            new[] { "Preparing the fan dub: {0}%",
                    "Préparation du fandub : {0} %",
                    "Fandub wird vorbereitet: {0} %",
                    "Preparando el fandub: {0} %",
                    "Preparazione del fandub: {0}%",
                    "ファン吹替を準備中：{0}%",
                    "팬 더빙 준비 중: {0}%" },
        ["Esse arquivo não é um pacote de fandub válido: "] =
            new[] { "That file is not a valid fan dub package: ",
                    "Ce fichier n'est pas un paquet de fandub valide : ",
                    "Diese Datei ist kein gültiges Fandub-Paket: ",
                    "Ese archivo no es un paquete de fandub válido: ",
                    "Questo file non è un pacchetto fandub valido: ",
                    "有効なファン吹替パッケージではありません：",
                    "올바른 팬 더빙 패키지가 아닙니다: " },
        ["Esse fandub é para outra edição do jogo: "] =
            new[] { "This fan dub is for another edition of the game: ",
                    "Ce fandub est pour une autre édition du jeu : ",
                    "Dieser Fandub ist für eine andere Ausgabe des Spiels: ",
                    "Este fandub es para otra edición del juego: ",
                    "Questo fandub è per un'altra edizione del gioco: ",
                    "このファン吹替は別の版向けです：",
                    "이 팬 더빙은 다른 판용입니다: " },
        ["Uma fala do fandub não cabe na cena: "] =
            new[] { "A line of the fan dub does not fit in its scene: ",
                    "Une réplique du fandub ne tient pas dans la scène : ",
                    "Eine Zeile des Fandubs passt nicht in die Szene: ",
                    "Una frase del fandub no cabe en la escena: ",
                    "Una battuta del fandub non entra nella scena: ",
                    "ファン吹替のセリフがシーンに収まりません：",
                    "팬 더빙의 대사가 장면에 맞지 않습니다: " },
        ["Já há um fandub instalado. Remova-o antes de instalar outro."] =
            new[] { "A fan dub is already installed. Remove it before installing another.",
                    "Un fandub est déjà installé. Supprimez-le avant d'en installer un autre.",
                    "Es ist bereits ein Fandub installiert. Entferne ihn zuerst.",
                    "Ya hay un fandub instalado. Quítalo antes de instalar otro.",
                    "C'è già un fandub installato. Rimuovilo prima di installarne un altro.",
                    "すでにファン吹替が入っています。先に削除してください。",
                    "이미 팬 더빙이 설치되어 있습니다. 먼저 제거하세요." },
        ["Esse fandub precisa da dublagem espanhola (voice-es), que não está nesta instalação."] =
            new[] { "This fan dub needs the Spanish dub (voice-es), which is not in this installation.",
                    "Ce fandub a besoin du doublage espagnol (voice-es), absent de cette installation.",
                    "Dieser Fandub braucht die spanische Synchro (voice-es), die hier nicht installiert ist.",
                    "Este fandub necesita el doblaje español (voice-es), que no está en esta instalación.",
                    "Questo fandub richiede il doppiaggio spagnolo (voice-es), assente in questa installazione.",
                    "このファン吹替にはスペイン語吹替（voice-es）が必要ですが、入っていません。",
                    "이 팬 더빙에는 스페인어 더빙(voice-es)이 필요하지만 설치되어 있지 않습니다." },
    };
}
