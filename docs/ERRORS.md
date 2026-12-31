# Códigos de erro / Error codes

Every message from the installer and the launcher starts with a code, such as `E113`. The code is the same in every
language, so a screenshot or a report tells at once what happened. The **ENVIAR RELATÓRIO / SEND REPORT** button in
the installer's error box opens a GitHub issue already filled in, with the code.

Toda mensagem do instalador e do launcher começa com um código, por exemplo `E113`. O código é igual em todos os
idiomas. O botão **ENVIAR RELATÓRIO** na caixa de erro do instalador abre uma issue no GitHub já preenchida, com o
código.

Ranges: 1xx discs · 2xx installation · 3xx saves · 4xx updates · 9xx Windows.

## 1xx — discs / discos

| Code | What happened | What to do |
|---|---|---|
| E101 | Archive (.zip, .7z, .rar), not a disc image | Extract the image inside it first |
| E102 | Wii disc, not GameCube | Pick the GameCube discs of the game |
| E103 | Not a disc image (or no disc image in the folder you dropped) | Pick the .iso / .gcm / .rvz / .wia / .gcz / .ciso of the disc |
| E104 | Not a GameCube disc image | Same as above |
| E105 | Disc of another game | Pick the Metal Gear Solid: The Twin Snakes discs |
| E106 | Not one of the game's two discs | Same as above |
| E107 | Dump incomplete: download or copy stopped | Download or copy it again |
| E108 | The disc's file table is damaged | Dump the disc again |
| E109 | Compressed disc file (RVZ/WIA/GCZ/CISO) damaged | Check it in Dolphin (Properties > Verify) and convert it again from the original dump |
| E110 | Discs swapped | Choose Disc 1 and then Disc 2 |
| E111 | The two discs are from different editions (different game ID) | Use Disc 1 and Disc 2 from the same edition |
| E112 | Edition not supported | Supported: USA, Europe (PAL), Japan, Korea; see [DUMPS.md](DUMPS.md) |
| E113 | Disc content differs from the original: modified (translation, patch, mod) or bad dump | Use a clean dump of your own discs; check it in Dolphin › Properties › Verify |
| E114 | A file of the disc is not the expected one | Same as E113 |
| E115 | A part of a split dump (`.partN.iso`) is missing | Keep every part together in the same folder |
| E116 | Disc 1 and Disc 2 are from different editions (Japan and Korea share GGSJA4) | Use both discs of the same edition |

## 2xx — installation / instalação

| Code | What happened | What to do |
|---|---|---|
| E201 | No destination folder chosen | Choose where to install |
| E202 | The destination folder already exists and has no older version of this edition | Choose a new folder: nothing that exists is overwritten |
| E203 | Not enough free space | Free space or choose another drive |
| E204 | Installer file damaged or missing | Extract the zip again (incomplete download, or the antivirus removed something) |
| E205 | Installer package damaged | Download the installer again |
| E206 | Installation damaged or incomplete | Install again in a new folder |
| E207 | The game is already open | Close it first |
| E208 | A part of the game's data is missing | Next to the installer: copy the part it names to the `pacotes` folder again. On the server: tell us on GitHub (what was downloaded is kept) |
| E209 | The data found is not the one this installer was made for | Download the newest installer |

## 3xx — saves

| Code | What happened | What to do |
|---|---|---|
| E301 | Not a Twin Snakes save | Pick a .raw card or .gci / .gcs / .sav saves of the game |
| E302 | Save damaged (CRC) | That save is left out |
| E303 | Save from an unknown version of the game | Send a report |
| E304 | The game's memory card is damaged | Nothing was changed; send a report |
| E305 | Not enough room on the memory card | 59 blocks, 3 per save; room for 1 new save is always kept |
| E306 | Game open while importing saves | Close the game first |

## 4xx — updates / atualizações

| Code | What happened | What to do |
|---|---|---|
| E401 | Update address not trusted | Nothing was changed; send a report |
| E402 | A tool the launcher opens the content with (`bin\tools`) is missing or changed, usually by an antivirus | Click CHECK in the launcher: it downloads it again |

## 5xx — dubs / dublagens

| Code | What happened | What to do |
|---|---|---|
| E501 | Not a full PlayStation disc image | Pick the .cue or .bin of the dump (an .iso leaves the sound out) |
| E502 | Not disc 1 of the Spanish Metal Gear Solid | Pick disc 1 of the Spanish edition (SLES-01734) |
| E503 | PlayStation disc image damaged | Dump the disc again |
| E504 | The Spanish dub mod (voice-es) is missing or was changed | Install the game's data again |
| E505 | This edition's cutscenes do not use the Spanish dub | Only the European edition does |
| E506 | The lines could not be made | Nothing was changed; send a report |
| E507 | Not a valid fan dub package | The message says which part is wrong; see [FANDUB.md](FANDUB.md) |
| E508 | The fan dub is for another edition of the game | Use the package made for your edition |
| E509 | A line of the fan dub does not fit in its scene | Its author must shorten or move that line |
| E510 | A fan dub is already installed | Remove it first |

## 9xx — Windows

| Code | What happened | What to do |
|---|---|---|
| E901 | No permission to write to that folder | Choose a folder of your own, for example C:\Games |
| E902 | Path too long for Windows | Choose a shorter folder |
| E903 | No internet connection | Check the internet, firewall or antivirus; downloads resume |
| E904 | File not found (moved, or drive removed) | Check and try again |
| E905 | File in use by another program (Dolphin with the disc open?) | Close it and try again |
| E906 | Read error on the drive (bad sector or failing drive) | Copy the image to another drive |
| E907 | Drive full | Free space and try again |
| E908 | Drive not ready (disconnected?) | Reconnect it |
| E909 | The file is in the cloud (OneDrive) and not downloaded | Right-click › Always keep on this device, or copy it to a local folder |
| E999 | Unexpected error | Send a report with the button in the error box |
