# Fan dubs / Fandublagens

The launcher (Windows) installs a fan dub from **a file on your computer**: FILES › **INSTALL FAN DUB**, or drop the
`.zst` on the window. It downloads nothing, and no fan dub comes with MGSTT. Use only recordings you have the right to
use.

O launcher (Windows) instala um fandub a partir de **um arquivo do seu computador**: ARQUIVOS › **INSTALAR FANDUB**, ou
solte o `.zst` na janela. Ele não baixa nada, e nenhum fandub vem com o MGSTT. Use só gravações que você tem o direito
de usar.

- One fan dub at a time; the same button turns it on and off and removes it.
- The Spanish dub's files and the discs are never changed: off or removed, the game plays what it played before.

## The package

A `.tar` compressed with zstd (`.zst`), at most 128 MB, 256 MB unpacked, its files at the top or in one folder.
Sounds are WAV, 16-bit PCM, 44,100 Hz, mono or stereo.

### Plain: `tempos.txt` and `fala_NN.wav`

For lines of the Spanish dub, European edition, disc 1. The first line of `tempos.txt` must name the scene (`setor` and
its first sector in `demo.dat`, in hexadecimal); each other line is `number;start;end`, in seconds of the scene:

```text
fala;inicio_s;fim_s (demo.dat setor 1F2FA)
01;86.423;90.370
02;90.557;92.970
```

`fala_01.wav` starts up to 0.08 s before its start time, never before the end of the line before.

### With `fandub.json`

For other languages, editions (`PAL`, `USA`, `JAP`) and disc 2:

```json
{
  "format": 1,
  "id": "my-dub",
  "name": "My dub",
  "author": "Who made it",
  "voices": "Who recorded it",
  "permission": "How the voices may be used",
  "language": "en",
  "region": "PAL",
  "base": "disc",
  "lines": [
    { "file": "line01.wav", "disc": 1, "scene": "1F2FA", "start": 86.343, "original": 0 }
  ]
}
```

- `id`: small letters, digits and `-`, 32 at most.
- `language`: a language of the game except `pt-br`, whose cutscenes are its own.
- `base`: `disc` (the disc's voices) or `voice-es` (over the Spanish dub, which must be installed).
- `original`: how much of the scene's own sound stays under the line, from 0 (none) to 1.

Refusals: E507 to E510 in [ERRORS.md](ERRORS.md).
