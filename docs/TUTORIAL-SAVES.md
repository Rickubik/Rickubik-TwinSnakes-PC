# Importar saves do GameCube / Import GameCube saves

[Português](#português) · [English](#english) · [Instalar / Install](TUTORIAL-INSTALAR.md)

---

## Português

Já jogou o Twin Snakes no Dolphin, no Nintendont ou num GameCube? Traga o seu progresso. O launcher converte o save de **qualquer região** para a **sua edição** na hora. Por exemplo: o save é PAL do Dolphin, mas a sua dump é USA, e ele vira USA sozinho. Vale PAL, USA, japonês e coreano, em qualquer combinação.

> A aba **SAVES** chega com a atualização **2.1.1** do launcher. Quando ela sair, o launcher mostra **ATUALIZAR** na tela inicial: é só clicar.

### O que dá para trazer

| De onde | Arquivo |
|---|---|
| **Dolphin** (cartão inteiro) | `MemoryCardA.USA.raw`, `MemoryCardA.EUR.raw` ou `MemoryCardA.JAP.raw`, em `Documentos\Dolphin Emulator\GC` |
| **Dolphin** (pasta GCI) | os `.gci` em `Documentos\Dolphin Emulator\GC\USA\Card A` (ou `EUR`, `JAP`) |
| **Nintendont** | o cartão `.raw` na pasta `saves` do cartão SD ou do pendrive |
| **GameCube de verdade** | o `.gci` copiado do cartão de memória (por exemplo, com o GCMM) |
| **GameShark / MaxDrive** | `.gcs` / `.sav` |

### Passo 1: abrir a aba SAVES

Feche o jogo, abra o launcher e clique em **SAVES** no menu da esquerda.

![Aba SAVES](img/tutorial/saves-01-aba.png)

### Passo 2: trazer os saves

Você tem dois jeitos:

- **PROCURAR NO DOLPHIN:** o launcher acha sozinho os cartões do Dolphin e mostra a lista. Os saves que cabem já vêm marcados, os mais novos primeiro. Clique numa linha para marcar ou desmarcar.
- **ESCOLHER ARQUIVO**, ou **arrastar o arquivo para a janela do launcher:** o save é convertido e gravado **na hora**.

![Lista de saves encontrados](img/tutorial/saves-02-lista.png)

Cada linha mostra a área, a data, o tempo de jogo e a conversão (por exemplo **PAL → USA**). Os símbolos:

- **■** marcado para importar
- **□** desmarcado
- **✓** já está no seu cartão
- **✕** save danificado (fica de fora)

### Passo 3: importar

Clique em **IMPORTAR**. O launcher converte, grava no cartão do jogo e mostra quantos entraram.

![Saves importados](img/tutorial/saves-03-importado.png)

### Passo 4: jogar

Clique em **JOGAR** e, no menu do jogo, escolha **CARREGAR JOGO**. Os saves importados estão lá.

### Bom saber

- **O cartão do jogo tem 59 blocos e cada save usa 3. O launcher importa até 18 saves e sempre deixa lugar para você salvar de novo** (com o cartão cheio, o jogo avisa na abertura que não há espaço). Se você trouxer mais, ele grava os mais novos e avisa quantos não couberam.
- **Nada se perde:** antes de mudar o cartão, o launcher guarda uma cópia do cartão anterior em `Profile\saves\backup`, dentro da pasta do jogo.
- **O mesmo save duas vezes não duplica:** ele aparece com **✓**.
- **Feche o jogo antes de importar.** O launcher avisa se o jogo estiver aberto.
- **Nenhum save do Twin Snakes no arquivo?** Confira se é o cartão certo (o Dolphin guarda um cartão por região: USA, EUR, JAP).

Problema? [Reporte um bug](https://github.com/Rickubik/Rickubik-TwinSnakes-PC/issues/new/choose) ou fale no nosso [Discord](https://discord.gg/Hh29Dy8FqV).

---

## English

Played Twin Snakes in Dolphin, Nintendont or on a GameCube? Bring your progress. The launcher converts a save from **any region** to **your edition** right away. For example: your save is a PAL Dolphin save but your dump is USA, and it becomes USA by itself. PAL, USA, Japanese and Korean all work, in any combination.

> The **SAVES** tab comes with launcher update **2.1.1**. When it is out, the launcher shows **UPDATE** on its home screen: just click it. (The pictures show the launcher in Portuguese; in English the same buttons are in English.)

### What you can bring

| From | File |
|---|---|
| **Dolphin** (whole card) | `MemoryCardA.USA.raw`, `MemoryCardA.EUR.raw` or `MemoryCardA.JAP.raw`, in `Documents\Dolphin Emulator\GC` |
| **Dolphin** (GCI folder) | the `.gci` files in `Documents\Dolphin Emulator\GC\USA\Card A` (or `EUR`, `JAP`) |
| **Nintendont** | the `.raw` card in the `saves` folder of the SD card or USB drive |
| **A real GameCube** | the `.gci` copied from the memory card (for example with GCMM) |
| **GameShark / MaxDrive** | `.gcs` / `.sav` |

### Step 1: open the SAVES tab

Close the game, open the launcher and click **SAVES** in the left menu.

![SAVES tab](img/tutorial/saves-01-aba.png)

### Step 2: bring your saves

Two ways:

- **FIND IN DOLPHIN:** the launcher finds Dolphin's memory cards by itself and lists the saves. The ones that fit are already ticked, newest first. Click a row to tick or untick it.
- **CHOOSE FILE**, or **drag the file onto the launcher window:** the save is converted and written **right away**.

![Saves found](img/tutorial/saves-02-lista.png)

Each row shows the area, the date, the play time and the conversion (for example **PAL → USA**). The marks:

- **■** ticked to import
- **□** not ticked
- **✓** already on your card
- **✕** damaged save (left out)

### Step 3: import

Click **IMPORT**. The launcher converts the saves, writes them to the game's card and tells you how many went in.

![Saves imported](img/tutorial/saves-03-importado.png)

### Step 4: play

Click **PLAY** and choose **LOAD GAME** in the game's menu. Your imported saves are there.

### Good to know

- **The game's card has 59 blocks and each save takes 3. The launcher imports up to 18 saves and always keeps room for you to save again** (with a full card the game warns at start that there is no space). If you bring more, it writes the newest ones and tells you how many did not fit.
- **Nothing is lost:** before changing the card, the launcher keeps a copy of the previous card in `Profile\saves\backup`, inside the game folder.
- **The same save twice is not duplicated:** it shows **✓**.
- **Close the game before importing.** The launcher tells you if the game is open.
- **No Twin Snakes saves in the file?** Check it is the right card (Dolphin keeps one card per region: USA, EUR, JAP).

Trouble? [Report a bug](https://github.com/Rickubik/Rickubik-TwinSnakes-PC/issues/new/choose) or ask on our [Discord](https://discord.gg/Hh29Dy8FqV).
