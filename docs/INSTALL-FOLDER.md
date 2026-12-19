# What the installer writes, and what the launcher connects to

[English](#english) · [Português](#português)

## English

Nothing in the install folder is hidden (since 2.1.3). Installs made with 2.1.0 to 2.1.2 marked some folders as hidden + system; the 2.1.3 launcher shows them again by itself the first time it opens, so you don't need to run any command.

### The install folder

| Item | What it is |
|---|---|
| `MGSTT.exe` | The launcher: PLAY, settings, saves, updates |
| `bin\` | The game and its libraries |
| `Data\` | Game data and controller mappings |
| `Discs\` | Disc 1 and Disc 2, made from your own dump |
| `rt\mods\` | Mods made from your discs (translations, audio, models) |
| `rt\texmods\` | Texture mods |
| `rt\textures\` | HD textures |
| `rt\case3d\` | The 3D game case on the title screen |
| `Profile\` | Your settings, memory card saves and logs |
| `update\` | Updates being downloaded, and a backup of the files they replace |
| `LICENCAS\` | Licenses of the project and of third-party software |
| `installation.json`, `installed-resources.json` | Which edition is installed, and the list of installed files with their SHA-256 |
| `README.txt` | This list, inside the folder |

(Installs made before 2.1.3 named the `rt` folders `s0` to `s3`; the 2.1.3 launcher renames them.)

### Outside the install folder

- **Desktop shortcut**: only if you tick it at the end of the install.
- **Error logs** in your temp folder (`%TEMP%`): `mgstt-launcher-erro.txt` if the launcher hits an error, and `MGSTT-report.txt` if you press SEND REPORT.
- **Windows registry**: nothing is written. The launcher only reads the Windows version (for the report) and where Dolphin keeps its saves (for the SAVES tab).

To uninstall, delete the install folder and, if you made one, the desktop shortcut.

### Network

- **Launcher**: only GitHub (`github.com`, `api.github.com` and GitHub's download hosts). At most every 6 hours it checks this repository's latest release; an update is applied only when you accept it, and every file is checked by size and SHA-256 before anything is replaced. SEND REPORT and REPORT A PROBLEM open a GitHub issue form in your browser, filled in for you to read before sending; the .zip with the logs stays in `Profile\reports` (the newest three) until you attach it yourself.
- **Game**: nothing by default. RetroAchievements connects only if you log in to it in the game's menu.
- No telemetry, no analytics, no accounts.

The launcher and installer source is in [`launcher/src`](../launcher/src).

## Português

Nada na pasta de instalação fica oculto (desde a 2.1.3). As instalações feitas com a 2.1.0 até a 2.1.2 marcavam algumas pastas como ocultas + sistema; o launcher 2.1.3 volta a mostrá-las sozinho na primeira vez que abre, sem você precisar rodar comando nenhum.

### A pasta de instalação

| Item | O que é |
|---|---|
| `MGSTT.exe` | O launcher: JOGAR, opções, saves, atualizações |
| `bin\` | O jogo e suas bibliotecas |
| `Data\` | Dados do jogo e mapeamento de controles |
| `Discs\` | Disco 1 e Disco 2, feitos a partir do seu próprio dump |
| `rt\mods\` | Mods feitos dos seus discos (traduções, áudio, modelos) |
| `rt\texmods\` | Mods de textura |
| `rt\textures\` | Texturas HD |
| `rt\case3d\` | A caixa 3D do jogo na tela de título |
| `Profile\` | Suas opções, saves do cartão de memória e logs |
| `update\` | Atualizações sendo baixadas e o backup dos arquivos que elas trocam |
| `LICENCAS\` | Licenças do projeto e dos programas de terceiros |
| `installation.json`, `installed-resources.json` | Qual edição está instalada e a lista dos arquivos instalados com o SHA-256 de cada um |
| `README.txt` | Esta lista, dentro da pasta |

(Instalações anteriores à 2.1.3 chamavam as pastas de `rt` de `s0` a `s3`; o launcher 2.1.3 as renomeia.)

### Fora da pasta de instalação

- **Atalho na Área de Trabalho**: só se você marcar no fim da instalação.
- **Logs de erro** na pasta temporária (`%TEMP%`): `mgstt-launcher-erro.txt` se o launcher der erro, e `MGSTT-report.txt` se você apertar ENVIAR RELATÓRIO.
- **Registro do Windows**: nada é gravado. O launcher só lê a versão do Windows (para o relatório) e onde o Dolphin guarda os saves (para a aba SAVES).

Para desinstalar, apague a pasta de instalação e, se criou, o atalho da Área de Trabalho.

### Rede

- **Launcher**: só o GitHub (`github.com`, `api.github.com` e os servidores de download do GitHub). No máximo a cada 6 horas ele confere o release mais novo deste repositório; uma atualização só é aplicada quando você aceita, e cada arquivo é conferido por tamanho e SHA-256 antes de qualquer troca. ENVIAR RELATÓRIO e RELATAR PROBLEMA abrem no navegador um formulário de issue do GitHub, já preenchido, para você ler antes de enviar; o .zip com os logs fica em `Profile\reports` (os três mais novos) até você mesmo anexar.
- **Jogo**: nada, por padrão. O RetroAchievements só se conecta se você fizer login nele pelo menu do jogo.
- Sem telemetria, sem estatísticas de uso, sem contas.

O código do launcher e do instalador está em [`launcher/src`](../launcher/src).
