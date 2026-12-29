# What the installer writes, and what the launcher connects to

[English](#english) · [Português](#português)

## English

Nothing in the install folder is hidden (since 2.1.3). Installs made with 2.1.0 to 2.1.2 marked some folders as hidden + system; the 2.1.3 launcher shows them again by itself the first time it opens, so you don't need to run any command.

### The install folder

| Item | What it is |
|---|---|
| `MGSTT.exe` | The launcher: PLAY, settings, saves, updates |
| `bin\` | The game and its libraries |
| `bin\tools\` | The free tools that open the content packs (since 2.1.12; their licenses are in `LICENCAS\`) |
| `Data\` | Game data and controller mappings |
| `Discs\` | Disc 1 and Disc 2, made from your own dump |
| `rt\mods\` | Mods made from your discs (translations, audio, models) |
| `rt\texmods\` | Texture mods |
| `rt\textures\` | HD textures |
| `rt\case3d\` | The 3D game case on the title screen |
| `Profile\` | Your settings, memory card saves and logs |
| `update\` | Updates being downloaded, and a backup of the files they replace |
| `update\content-kept\` | Files of ours that you had changed, as you had them, when a content update put the new ones in place |
| `LICENCAS\` | Licenses of the project and of third-party software |
| `installation.json`, `installed-resources.json` | Which edition is installed, and the list of installed files with their SHA-256 |
| `README.txt` | This list, inside the folder |

### Going back to the version before

Your saves and settings stay where they are in both ways. A save state opens only in the version that made it.

- **Updated by the launcher:** close the game and the launcher, then copy everything inside `update\backup\` over the installation folder, replacing the files. The backup is of the last update only.
- **Updated by the installer, over the folder:** the older one is still beside it, as `<folder> (<version>)`. Rename the new folder and give the old one its name again. What you saved since is in the new folder's `Profile\`.

(Installs made before 2.1.3 named the `rt` folders `s0` to `s3`; the 2.1.3 launcher renames them.)

### Outside the install folder

- **Desktop shortcut**: only if you tick it at the end of the install.
- **Error logs** in your temp folder (`%TEMP%`): `mgstt-launcher-erro.txt` if the launcher hits an error, and `MGSTT-report.txt` if you press SEND REPORT.
- **Windows registry**: nothing is written. The launcher only reads the Windows version (for the report) and where Dolphin keeps its saves (for the SAVES tab).

To uninstall, delete the install folder and, if you made one, the desktop shortcut.

### Network

- **Launcher, the program**: GitHub (`github.com`, `api.github.com` and GitHub's download hosts). At most every 6 hours it checks this repository's latest release; an update is applied only when you accept it, and every file is checked by size and SHA-256 before anything is replaced.
- **Launcher, the game's content** (since 2.1.12): the project's data server, over HTTPS, at the address in `Data\Config\content.json`. That file comes with the program's update and names one list and its SHA-256; no other list is taken. The launcher reads the list once per version, compares it with what you have and tells you how much there is to download. Nothing is downloaded until you press the button. Only what is missing or changed is fetched, a download that was interrupted goes on from where it stopped, every file is checked, and only then the files change places, with the game closed; if anything fails, all of them go back. Your saves, settings, own mods and controller mappings are not touched, and your discs are not asked for again. Content that the project may not give away is not on the server: the launcher does not ask for it and leaves what you have.
- SEND REPORT and REPORT A PROBLEM open a GitHub issue form in your browser, filled in for you to read before sending; the .zip with the logs stays in `Profile\reports` (the newest three) until you attach it yourself.
- **Linux, the AppImage**: at each start, unless `check_updates` is off, it asks GitHub for this repository's latest release. When you accept it, the new AppImage is downloaded, checked against the release's `SHA256SUMS.txt` and put in the old one's place. The .tar.gz and the Android app ask nothing.
- **Linux and Android, Extra content**: from the same data server, only what you choose, each file checked by SHA-256.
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
| `bin\tools\` | As ferramentas livres que abrem os pacotes de conteúdo (desde a 2.1.12; as licenças estão em `LICENCAS\`) |
| `Data\` | Dados do jogo e mapeamento de controles |
| `Discs\` | Disco 1 e Disco 2, feitos a partir do seu próprio dump |
| `rt\mods\` | Mods feitos dos seus discos (traduções, áudio, modelos) |
| `rt\texmods\` | Mods de textura |
| `rt\textures\` | Texturas HD |
| `rt\case3d\` | A caixa 3D do jogo na tela de título |
| `Profile\` | Suas opções, saves do cartão de memória e logs |
| `update\` | Atualizações sendo baixadas e o backup dos arquivos que elas trocam |
| `update\content-kept\` | Arquivos nossos que você tinha mudado, do jeito que estavam, quando uma atualização de conteúdo pôs os novos no lugar |
| `LICENCAS\` | Licenças do projeto e dos programas de terceiros |
| `installation.json`, `installed-resources.json` | Qual edição está instalada e a lista dos arquivos instalados com o SHA-256 de cada um |
| `README.txt` | Esta lista, dentro da pasta |

### Voltar à versão anterior

Seus saves e ajustes ficam onde estão nos dois casos. Um estado rápido só abre na versão que o fez.

- **Atualizou pelo launcher:** feche o jogo e o launcher e copie tudo o que há em `update\backup\` por cima da pasta da instalação, trocando os arquivos. O backup é só da última atualização.
- **Atualizou pelo instalador, por cima da pasta:** a versão antiga continua ao lado, como `<pasta> (<versão>)`. Mude o nome da pasta nova e devolva o nome à antiga. O que você salvou depois está no `Profile\` da pasta nova.

(Instalações anteriores à 2.1.3 chamavam as pastas de `rt` de `s0` a `s3`; o launcher 2.1.3 as renomeia.)

### Fora da pasta de instalação

- **Atalho na Área de Trabalho**: só se você marcar no fim da instalação.
- **Logs de erro** na pasta temporária (`%TEMP%`): `mgstt-launcher-erro.txt` se o launcher der erro, e `MGSTT-report.txt` se você apertar ENVIAR RELATÓRIO.
- **Registro do Windows**: nada é gravado. O launcher só lê a versão do Windows (para o relatório) e onde o Dolphin guarda os saves (para a aba SAVES).

Para desinstalar, apague a pasta de instalação e, se criou, o atalho da Área de Trabalho.

### Rede

- **Launcher, o programa**: o GitHub (`github.com`, `api.github.com` e os servidores de download do GitHub). No máximo a cada 6 horas ele confere o release mais novo deste repositório; uma atualização só é aplicada quando você aceita, e cada arquivo é conferido por tamanho e SHA-256 antes de qualquer troca.
- **Launcher, o conteúdo do jogo** (desde a 2.1.12): o servidor de dados do projeto, por HTTPS, no endereço que está em `Data\Config\content.json`. Esse arquivo vem com a atualização do programa e diz qual é a lista e o SHA-256 dela; nenhuma outra lista é aceita. O launcher lê a lista uma vez por versão, compara com o que você tem e diz quanto há para baixar. Nada é baixado antes de você apertar o botão. Só vem o que falta ou mudou, um download interrompido continua de onde parou, cada arquivo é conferido, e só então os arquivos trocam de lugar, com o jogo fechado; se algo falhar, todos voltam. Seus saves, ajustes, mods próprios e mapeamentos de controle não são tocados, e os discos não são pedidos de novo. O conteúdo que o projeto não pode distribuir não está no servidor: o launcher não pede e deixa o que você tem.
- ENVIAR RELATÓRIO e RELATAR PROBLEMA abrem no navegador um formulário de issue do GitHub, já preenchido, para você ler antes de enviar; o .zip com os logs fica em `Profile\reports` (os três mais novos) até você mesmo anexar.
- **Linux, o AppImage**: a cada início, a não ser com `check_updates` desligado, ele pergunta ao GitHub qual é o release mais novo deste repositório. Se você aceitar, o AppImage novo é baixado, conferido pelo `SHA256SUMS.txt` do release e posto no lugar do antigo. O .tar.gz e o app do Android não perguntam nada.
- **Linux e Android, Conteúdo extra**: do mesmo servidor de dados, só o que você escolher, cada arquivo conferido por SHA-256.
- **Jogo**: nada, por padrão. O RetroAchievements só se conecta se você fizer login nele pelo menu do jogo.
- Sem telemetria, sem estatísticas de uso, sem contas.

O código do launcher e do instalador está em [`launcher/src`](../launcher/src).
