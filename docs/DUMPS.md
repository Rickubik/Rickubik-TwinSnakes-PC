# Quais dumps o instalador aceita / Which dumps the installer accepts

[Português](#português) · [English](#english)

## Português

O instalador 2.1.1 confere os discos pelo **conteúdo do jogo** (os arquivos do disco), não pelo arquivo byte a byte.
Para cada edição, ele aceita qualquer cópia limpa dos seus próprios discos, em **qualquer formato**:

- **ISO / GCM completa** (dump padrão, como o do Redump ou do CleanRip): 1.459.978.240 bytes por disco;
- **NKit** (`.nkit.iso`);
- **ISO reduzida ou "scrubbed"** (cortada no fim ou com o enchimento zerado);
- **RVZ, WIA, GCZ e CISO** (os formatos comprimidos do Dolphin): lidos direto, sem converter antes.

O instalador **recusa**:

- arquivos **compactados** (`.zip`, `.7z`, `.rar`): extraia a imagem de dentro deles primeiro;
- ISO **modificada**: tradução de fãs, patch, mod ou hack;
- disco **danificado** ou download incompleto;
- **Disco 1 e Disco 2 de edições diferentes**.

Cada edição tem dois discos, Disco 1 e Disco 2, e os dois precisam ser da mesma edição. Toda edição recebe todos os
idiomas do MGSTT, inclusive o português (Brasil).

| Edição | Código | Idiomas originais do disco |
|---|---|---|
| USA | GGSEA4 | inglês |
| Europa (PAL) | GGSPA4 | inglês, francês, alemão, espanhol, italiano |
| Japão | GGSJA4 | inglês, japonês |
| Coreia (patch coreano dos discos japoneses) | GGSJA4 | coreano |

### Como conferir o seu dump

- **No Dolphin:** botão direito no jogo › Propriedades › Verificar › Verificar integridade. O Dolphin mostra se o dump
  bate com o banco do Redump.
- **Pelos hashes:** compare a sua ISO completa com a tabela no fim desta página (7-Zip: botão direito › CRC SHA ›
  SHA-1).

Os valores são os do [Redump](http://redump.org/discs/system/gc/quicksearch/snakes/) para as ISOs completas. Um NKit, uma
ISO reduzida ou um RVZ têm outro hash e outro tamanho, mas são aceitos do mesmo jeito se o conteúdo for o original.

## English

The 2.1.1 installer checks the discs by **the game's content** (the files on the disc), not by the file's exact bytes.
For each edition it accepts any clean copy of your own discs, in **any format**:

- **full ISO / GCM** (standard dump, as from Redump or CleanRip): 1,459,978,240 bytes per disc;
- **NKit** (`.nkit.iso`);
- **trimmed or scrubbed ISO** (cut at the end, or with the padding zeroed);
- **RVZ, WIA, GCZ and CISO** (Dolphin's compressed formats): read directly, no conversion needed.

The installer **refuses**:

- **archives** (`.zip`, `.7z`, `.rar`): extract the image inside them first;
- a **modified** ISO: fan translation, patch, mod or hack;
- a **damaged** disc or an incomplete download;
- **Disc 1 and Disc 2 from different editions**.

Each edition has two discs, Disc 1 and Disc 2, and both must be from the same edition. Every edition gets all of
MGSTT's languages, Brazilian Portuguese included.

| Edition | Game ID | Disc's original languages |
|---|---|---|
| USA | GGSEA4 | English |
| Europe (PAL) | GGSPA4 | English, French, German, Spanish, Italian |
| Japan | GGSJA4 | English, Japanese |
| Korea (Korean patch of the Japanese discs) | GGSJA4 | Korean |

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
