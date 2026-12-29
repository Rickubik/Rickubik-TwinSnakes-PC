# Known limits

[English](#english) · [Português](#português)

What the port does not do, or does only partly, as of version 2.1.15. A fault that is not here is worth a
[report](REPORTING.md).

## English

### Every system

- Both discs of the same edition are needed, from your own copy. Discs with a change other than the Korean patch are refused.
- **Save states** belong to the program that made them: another version, another edition or another system refuses them, and says so. The game's own saves (the memory card) carry over between versions and systems.
- **VR Missions**: the original's MOVIES, PHOTO and ALBUM are not included.
- 4x anti-aliasing froze a Radeon Vega 8 (integrated) under Direct3D 12. If the graphics card stops in the first frames, the next start turns anti-aliasing off and says so.
- The faces, textures and voices of the content packs come from the project's server the first time. Without internet, the installer needs the packs in the `pacotes` folder beside it; the installed game needs no internet.

### Windows

- Windows 10 or 11, 64-bit, with a card that has Direct3D 12 or Vulkan.
- Without AVX2, FMA, BMI2 and MOVBE in the processor, a slower module of the game is used.
- The folder to install in can have up to 100 letters in its whole path: Windows takes 259 for a file's, and the texture packs have long names. The installer says so before it copies anything (E902).

### Linux (x86-64)

- Vulkan only, and still being tested.
- There is no separate installer: the discs and the extra content are chosen in the game's own start screen.
- The remade opening movies are not there; the disc's own play.

### Android

- Android 11 or newer, 64-bit ARM, Vulkan 1.1, and still being tested.
- The discs' images have to be on the device.

### Other systems

- There is no macOS version.

## Português

### Em todos os sistemas

- São necessários os dois discos da mesma edição, da sua própria cópia. Discos com outra mudança que não o patch coreano são recusados.
- **Estados salvos** valem só no programa que os gravou: outra versão, outra edição ou outro sistema os recusa, com aviso. Os saves do próprio jogo (o memory card) servem entre versões e sistemas.
- **Missões VR**: FILMES, FOTO e ÁLBUM do original não estão incluídos.
- O anti-aliasing 4x travou uma Radeon Vega 8 (integrada) com Direct3D 12. Se a placa de vídeo parar nos primeiros quadros, a próxima abertura desliga o anti-aliasing e avisa.
- Os rostos, texturas e vozes dos pacotes de conteúdo vêm do servidor do projeto na primeira vez. Sem internet, o instalador precisa dos pacotes na pasta `pacotes` ao lado dele; o jogo instalado não precisa de internet.

### Windows

- Windows 10 ou 11, 64 bits, com uma placa que tenha Direct3D 12 ou Vulkan.
- Sem AVX2, FMA, BMI2 e MOVBE no processador, é usado um módulo mais lento do jogo.
- A pasta de instalação pode ter até 100 letras no caminho inteiro: o Windows aceita 259 no de um arquivo, e os pacotes de texturas têm nomes longos. O instalador avisa antes de copiar qualquer coisa (E902).

### Linux (x86-64)

- Só Vulkan, e ainda em teste.
- Não há instalador separado: os discos e o conteúdo extra são escolhidos na tela inicial do próprio jogo.
- Os filmes de abertura refeitos não estão lá; tocam os do disco.

### Android

- Android 11 ou mais novo, ARM de 64 bits, Vulkan 1.1, e ainda em teste.
- As imagens dos discos precisam estar no aparelho.

### Outros sistemas

- Não há versão para macOS.
