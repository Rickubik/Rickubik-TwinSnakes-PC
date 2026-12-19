# Como instalar o MGSTT 2.1 / How to install MGSTT 2.1

[Português](#português) · [English](#english) · [Importar saves / Import saves](TUTORIAL-SAVES.md)

---

## Português

### Antes de começar

- **Windows 10 ou 11 (64 bits)** e uma placa de vídeo com DirectX 12 ou Vulkan.
- **Espaço livre:** cerca de **21 GB** no disco onde você vai instalar. O instalador mostra quanto precisa e quanto tem.
- **Internet durante a instalação:** o instalador baixa os pacotes de dados da sua edição (cerca de 4,9 GB no PAL e 5,5 GB no USA, JAP e KO).
- **Os 2 discos do seu jogo original**, *Metal Gear Solid: The Twin Snakes* de GameCube, em dump de qualquer formato (ISO, NKit, RVZ, WIA, GCZ ou CISO). Vale PAL, USA, japonês ou coreano. **O jogo não vem no pacote** e não compartilhamos dumps.

> **Como ter a dump dos seus discos:** use um Wii ou Wii U desbloqueado com o **CleanRip**, ou a mesma dump que você já usa no Dolphin. Qualquer formato serve a partir da 2.1.1: **ISO**, **NKit**, ISO reduzida, **.rvz**, **.wia**, **.gcz** e **.ciso**, sem converter. Só arquivos **.zip**, **.7z** ou **.rar** precisam ser extraídos antes. Veja [as dumps aceitas e os hashes do Redump](DUMPS.md#português).

### Passo 1: baixar e extrair

1. Baixe o **MGSTT-2.1.6-Instalador.zip** na página de [Releases](https://github.com/Rickubik/Rickubik-TwinSnakes-PC/releases/latest).
2. Clique com o botão direito no zip e escolha **Extrair tudo...**. **Não** abra o instalador de dentro do zip.
3. Na pasta extraída, abra o **Instalar-MGSTT.exe**.

> Se o Windows mostrar "O Windows protegeu o computador", clique em **Mais informações** e depois em **Executar assim mesmo**. O instalador e o jogo levam a assinatura própria do projeto (RICKUBIK), mas ainda não um certificado de código reconhecido pelo Windows, e por isso ele avisa.
>
> Se aparecer **"O Controle Inteligente de Aplicativos bloqueou…"** (Smart App Control, Windows 11), não há botão para executar: esse recurso bloqueia todo programa sem certificado. A única saída é desligá-lo em Segurança do Windows › Controle de aplicativos e do navegador › Controle Inteligente de Aplicativos. Em algumas versões do Windows ele não volta a ligar depois sem reinstalar o sistema, então decida com calma.

### Passo 2: escolher o idioma

Escolha o idioma. Ele vale para o instalador, para o launcher e para o jogo, e dá para trocar depois em Configurações.

![Escolher o idioma](img/tutorial/instalar-01-idioma.png)

### Passo 3: escolher os discos

Clique em **PROCURAR** no **DISCO 1** e escolha a dump do disco 1. Faça o mesmo no **DISCO 2**.

![Escolher os discos](img/tutorial/instalar-02-discos.png)

O instalador lê os discos e mostra a edição que encontrou (PAL, USA, JAP ou KO). A edição é confirmada pelo conteúdo do jogo durante a instalação: se a dump estiver modificada, danificada ou incompleta, ele avisa antes de instalar o resto.

![Discos reconhecidos](img/tutorial/instalar-03-discos-ok.png)

### Passo 4: escolher a pasta

Em **DESTINO** fica a pasta nova onde o jogo vai ser instalado. Para trocar, clique em **ALTERAR**. Logo abaixo aparecem o espaço necessário e o espaço livre. Deixe marcado **Criar atalho na Área de Trabalho** se quiser o atalho, e clique em **INSTALAR**.

### Passo 5: instalar

Espere a barra chegar ao fim. Cada arquivo é conferido (SHA-256) enquanto é copiado, e nada fora da pasta nova é alterado. Se cancelar, nada fica para trás.

![Instalando](img/tutorial/instalar-04-progresso.png)

### Passo 6: pronto

Quando aparecer **OPERAÇÃO PRONTA**, clique em **ABRIR O LAUNCHER**. Os seus saves ficam em `Profile\saves`, dentro da pasta do jogo.

![Instalação concluída](img/tutorial/instalar-05-pronto.png)

### Passo 7: jogar

No launcher, clique no botão redondo **JOGAR**. O launcher também avisa quando sai atualização: é só clicar em **ATUALIZAR**.

![Launcher](img/tutorial/launcher-inicio.png)

### Deu problema?

- **"Edição não reconhecida" ou erro de conteúdo:** a dump está incompleta, modificada (tradução, patch) ou é de outro jogo. Confira os hashes em [DUMPS.md](DUMPS.md#português) ou faça a dump de novo.
- **"Precisa de X GB":** escolha outra pasta em **ALTERAR**, num disco com mais espaço.
- **Outro erro:** [reporte um bug](https://github.com/Rickubik/Rickubik-TwinSnakes-PC/issues/new/choose) ou fale no nosso [Discord](https://discord.gg/Hh29Dy8FqV), canal *bugs*.

Já tem saves do Dolphin ou do GameCube? Veja [como importar seus saves](TUTORIAL-SAVES.md).

---

## English

### Before you start

- **Windows 10 or 11 (64-bit)** and a graphics card with DirectX 12 or Vulkan.
- **Free space:** about **21 GB** on the drive you install to. The installer shows how much it needs and how much you have.
- **Internet while installing:** the installer downloads your edition's data packs (about 4.9 GB for PAL, 5.5 GB for USA, JAP and KO).
- **Both discs of your original game**, *Metal Gear Solid: The Twin Snakes* for GameCube, as dumps in any format (ISO, NKit, RVZ, WIA, GCZ or CISO). PAL, USA, Japanese or Korean all work. **The game is not included** and we do not share dumps.

> **How to dump your discs:** use a homebrewed Wii or Wii U with **CleanRip**, or the same dump you already play in Dolphin. From 2.1.1 any format works: **ISO**, **NKit**, trimmed ISO, **.rvz**, **.wia**, **.gcz** and **.ciso**, no conversion needed. Only **.zip**, **.7z** or **.rar** files must be extracted first. See [accepted dumps and Redump hashes](DUMPS.md#english).

### Step 1: download and extract

1. Download **MGSTT-2.1.6-Instalador.zip** from [Releases](https://github.com/Rickubik/Rickubik-TwinSnakes-PC/releases/latest).
2. Right-click the zip and choose **Extract All...**. Do **not** run the installer from inside the zip.
3. In the extracted folder, open **Instalar-MGSTT.exe**.

> If Windows says "Windows protected your PC", click **More info** and then **Run anyway**. The installer and the game carry the project's own signature (RICKUBIK), but not yet a code-signing certificate Windows recognizes, so it warns.
>
> If you see **"Smart App Control blocked…"** (Windows 11), there is no run button: that feature blocks every program without a certificate. The only way is to turn it off in Windows Security › App & browser control › Smart App Control. On some Windows versions it cannot be turned back on without reinstalling Windows, so decide calmly.

### Step 2: pick the language

Pick your language. It applies to the installer, the launcher and the game, and you can change it later in Settings.

![Pick the language](img/tutorial/instalar-01-idioma.png)

### Step 3: pick the discs

Click **PROCURAR** (browse) next to **DISCO 1** and choose your disc 1 dump. Do the same for **DISCO 2**. (The pictures show the installer in Portuguese; in English the same buttons are in English.)

![Pick the discs](img/tutorial/instalar-02-discos.png)

The installer reads the discs and shows the edition it found (PAL, USA, JAP or KO). The edition is confirmed by the game's content during the install: a modified, damaged or incomplete dump is reported before the rest is installed.

![Discs recognized](img/tutorial/instalar-03-discos-ok.png)

### Step 4: pick the folder

**DESTINO** (destination) is the new folder the game installs to. Click **ALTERAR** (change) to pick another one; the space needed and the free space are shown below it. Keep **Create a desktop shortcut** ticked if you want one, then click **INSTALAR** (install).

### Step 5: install

Wait for the bar to finish. Every file is checked (SHA-256) while it is copied, and nothing outside the new folder is changed. Cancelling leaves nothing behind.

![Installing](img/tutorial/instalar-04-progresso.png)

### Step 6: done

When you see **OPERAÇÃO PRONTA** (ready), click **ABRIR O LAUNCHER** (open the launcher). Your saves live in `Profile\saves` inside the game folder.

![Install finished](img/tutorial/instalar-05-pronto.png)

### Step 7: play

In the launcher, click the round **PLAY** button. The launcher also tells you when an update is out: just click **UPDATE**.

![Launcher](img/tutorial/launcher-inicio.png)

### Trouble?

- **"Edition not recognized" or a content error:** the dump is incomplete, modified (translation, patch) or another game. Check the hashes in [DUMPS.md](DUMPS.md#english) or dump it again.
- **"Needs X GB":** pick another folder with **ALTERAR**, on a drive with more space.
- **Anything else:** [report a bug](https://github.com/Rickubik/Rickubik-TwinSnakes-PC/issues/new/choose) or ask on our [Discord](https://discord.gg/Hh29Dy8FqV), channel *bugs*.

Already have Dolphin or GameCube saves? See [how to import your saves](TUTORIAL-SAVES.md).
