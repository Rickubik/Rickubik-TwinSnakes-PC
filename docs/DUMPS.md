# Quais dumps o instalador aceita / Which dumps the installer accepts

[Português](#português) · [English](#english)

## Português

O instalador (2.1.1 e 2.1.2) confere os discos pelo **conteúdo do jogo** (os arquivos do disco), não pelo arquivo byte a byte.
Para cada edição, ele aceita qualquer cópia limpa dos seus próprios discos, em **qualquer formato**:

- **ISO / GCM completa** (dump padrão, como o do Redump ou do CleanRip): 1.459.978.240 bytes por disco;
- **NKit** (`.nkit.iso`);
- **ISO reduzida ou "scrubbed"** (cortada no fim ou com o enchimento zerado);
- **RVZ, WIA, GCZ e CISO** (os formatos comprimidos do Dolphin): lidos direto, sem converter antes;
- **dump dividido em partes** pelo CleanRip num cartão FAT32 (`GAMEID.part0.iso`, `GAMEID.part1.iso`...), a partir da
  2.1.2: deixe todas as partes na mesma pasta e escolha qualquer uma delas;
- **uma pasta inteira**, a partir da 2.1.2: arraste a pasta com os dois discos para a janela, e o instalador acha os
  dois.

Uma ISO reduzida ou NKit é completada até o tamanho cheio do disco na instalação, com bytes zerados no fim. Assim o
jogo nunca lê além do fim do arquivo.

O instalador **recusa**:

- arquivos **compactados** (`.zip`, `.7z`, `.rar`): extraia a imagem de dentro deles primeiro;
- ISO **modificada** (menos o patch coreano, versões 1.11 e 1.12): tradução de fãs, patch, mod ou hack, como os mods de trilha sonora que trocam arquivos no disco.
  Use o dump limpo; os mods do MGSTT já vêm na instalação;
- disco **danificado** ou download incompleto. Um disco 2 mal dumpado já travou a luta com o Vulcan Raven no Dolphin,
  e o instalador barra isso antes;
- **Disco 1 e Disco 2 de edições diferentes**, inclusive Japão com Coreia, que usam o mesmo código GGSJA4.

Cada edição tem uma revisão conhecida, a 0. Se você tiver uma reedição, como a Player's Choice dos EUA, e o instalador
recusar os discos com E113, mande o relatório pelo botão **ENVIAR RELATÓRIO**. Assim dá para acrescentar essa revisão.

Cada edição tem dois discos, Disco 1 e Disco 2, e os dois precisam ser da mesma edição. Toda edição recebe todos os
idiomas do MGSTT, inclusive o português (Brasil).

| Edição | Código | Idiomas originais do disco |
|---|---|---|
| USA | GGSEA4 | inglês |
| Europa (PAL) | GGSPA4 | inglês, francês, alemão, espanhol, italiano |
| Japão | GGSJA4 | inglês, japonês |
| Coreia (patch coreano 1.11 ou 1.12 dos discos japoneses) | GGSJA4 | coreano |

### Como conferir o seu dump

- **No Dolphin:** botão direito no jogo › Propriedades › Verificar › Verificar integridade. O Dolphin mostra se o dump
  bate com o banco do Redump.
- **Pelos hashes:** compare a sua ISO completa com a tabela no fim desta página (7-Zip: botão direito › CRC SHA ›
  SHA-1).

Os valores são os do [Redump](http://redump.org/discs/system/gc/quicksearch/snakes/) para as ISOs completas. Um NKit, uma
ISO reduzida ou um RVZ têm outro hash e outro tamanho, mas são aceitos do mesmo jeito se o conteúdo for o original.

## English

The installer (2.1.1 and 2.1.2) checks the discs by **the game's content** (the files on the disc), not by the file's exact bytes.
For each edition it accepts any clean copy of your own discs, in **any format**:

- **full ISO / GCM** (standard dump, as from Redump or CleanRip): 1,459,978,240 bytes per disc;
- **NKit** (`.nkit.iso`);
- **trimmed or scrubbed ISO** (cut at the end, or with the padding zeroed);
- **RVZ, WIA, GCZ and CISO** (Dolphin's compressed formats): read directly, no conversion needed;
- a **dump split in parts** by CleanRip on a FAT32 card (`GAMEID.part0.iso`, `GAMEID.part1.iso`...), from 2.1.2 on:
  keep every part in the same folder and pick any of them;
- **a whole folder**, from 2.1.2 on: drag the folder with both discs onto the window and the installer finds them.

A trimmed or NKit image is padded to the full disc size during installation, with zeroed bytes at the end, so the
game never reads past the end of the file.

The installer **refuses**:

- **archives** (`.zip`, `.7z`, `.rar`): extract the image inside them first;
- a **modified** ISO (other than the Korean patch, versions 1.11 and 1.12): fan translation, patch, mod or hack, such as soundtrack mods that replace files on the disc. Use
  the clean dump; MGSTT's own mods come with the installation;
- a **damaged** disc or an incomplete download. A badly dumped disc 2 is known to freeze the Vulcan Raven fight in
  Dolphin, and the installer stops it first;
- **Disc 1 and Disc 2 from different editions**, Japan with Korea included, which share the game ID GGSJA4.

Each edition has one known revision, 0. If you own a reprint, such as the USA Player's Choice, and the installer
refuses the discs with E113, send the report with the **SEND REPORT** button so that revision can be added.

Each edition has two discs, Disc 1 and Disc 2, and both must be from the same edition. Every edition gets all of
MGSTT's languages, Brazilian Portuguese included.

| Edition | Game ID | Disc's original languages |
|---|---|---|
| USA | GGSEA4 | English |
| Europe (PAL) | GGSPA4 | English, French, German, Spanish, Italian |
| Japan | GGSJA4 | English, Japanese |
| Korea (Korean patch 1.11 or 1.12 of the Japanese discs) | GGSJA4 | Korean |

### How to check your dump

- **In Dolphin:** right-click the game › Properties › Verify › Verify Integrity. Dolphin tells you whether the dump
  matches the Redump database.
- **By hash:** compare your full ISO with the table at the end of this page (7-Zip: right-click › CRC SHA › SHA-1).

The values are [Redump](http://redump.org/discs/system/gc/quicksearch/snakes/)'s, for full ISOs. An NKit, a trimmed ISO or
an RVZ has a different hash and size, but is accepted all the same when its content is the original.

## Redump (full ISO / ISO completa, 1,459,978,240 bytes)

| Edition | Disc | CRC32 | MD5 | SHA-1 |
|---|---|---|---|---|
| USA | 1 | `02ab12f2` | `0720e3d3fe42587b2ce22fbb8a60b847` | `e7ef51fd4e1d6030213b03cb315259c88e8474f8` |
| USA | 2 | `ff7bcd0a` | `8d316f3b9438977101b7b8e0cb5c1418` | `53feecef9a16509d82946dee6a88d353c054f1ae` |
| Europe (PAL) | 1 | `09bf72f6` | `4d44fc6da6d2fbc7a47e7fdda868139c` | `8335976eda2ffe46986e9251574c62befc8e8c0a` |
| Europe (PAL) | 2 | `95986481` | `f8bf95d701e46bdbaf9e4a9f9b632c04` | `28f3e671242b291ffbe825d0725258f7dbf09362` |
| Japan | 1 | `dc5c4e83` | `796319a44e67e9d34e90482d36b26e18` | `7ddfe2365b1ac00e80a5d6c69305766965b2538c` |
| Japan | 2 | `7d103293` | `4b0bc9bfe1c4098725bef272f5e03f4d` | `6669fbed0207282890a9a1c0d897c8c79de8c475` |
