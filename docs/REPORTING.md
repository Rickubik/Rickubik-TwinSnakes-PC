# Reporting bugs and testing / Como reportar bugs e testar

**English** · [Português](#português)

## English

Reports are welcome and read. They are how this port gets better on PCs we do not own. **Report a problem** stays in the game and in the launcher while the project is in beta.

### Pick the right form

| Form | Use it for |
| --- | --- |
| [Bug report](../../../issues/new?template=1-bug-report.yml) | Something is wrong: a crash, a visual glitch, a wrong text, a menu that does not respond, a sound missing. |
| [Setup test](../../../issues/new?template=2-setup-test.yml) | How the game runs on your PC with a preset. Good and bad results are equally useful. |
| [Settings report](../../../issues/new?template=3-settings-report.yml) | You changed settings by hand and found something better, worse or broken. |

### Before you report

1. **Use a preset.** Options → Graphics → Preset: **ORIGINAL GAMECUBE** (the console's picture and speed), **NEXT GEN** (4K, MSAA, HD textures) or **MIX**. Most picture and speed problems come from hand-made settings; tell us if a preset fixes yours.
2. **Update your GPU driver** and close overlays and recorders you do not need.
3. **Try the other graphics API** (Direct3D 12 / Vulkan) and say whether the problem follows.
4. **Search the open issues.** If yours is there, add your PC and a 👍 instead of a new report.

### What helps most

- Steps that make it happen again, starting from the title screen or a save.
- A short video or screenshots. Video shows flicker and stutter that screenshots miss.
- For a crash, and for anything else if you can: **the report**. When the problem shows, pause the game (Select) and choose **REPORT A PROBLEM**: the game keeps that moment as a save state and opens the report's window. From the launcher: FILES → **REPORT A PROBLEM**. You choose the session from a list with date, time and place, a save state if you want, and say what happened; it makes a .zip with the logs and your settings and opens the bug form filled in: drag the .zip into it. After a session that did not close normally, the launcher offers it by itself. Folders, your Windows user name, the PC's name and the RetroAchievements account are left out; your memory card goes in only if you tick the box. A save state is the game's memory at that moment, so it goes encrypted: only the project can open it. By hand: the newest file in `Profile\logs`.
- Your CPU, GPU with driver version, RAM, Windows version, resolution and refresh rate.

### Never upload

Disc images, files from the game discs, BIOS, keys, or anything that is not yours to share. Reports that contain them are deleted. Your own save files and screenshots are fine.

### How reports are handled

Every report gets a label (`triage` → `confirmed` → `fixed in <version>`). Setup tests feed the [tested setups](../README.md#tested-setups) table and the preset defaults. We may ask you to test a fix before it ships.

## Português

Relatórios são bem-vindos e lidos. É por eles que o port melhora em PCs que não temos. **Relatar um problema** fica ativo no jogo e no launcher enquanto o projeto estiver em beta.

### Escolha o formulário certo

| Formulário | Para quê |
| --- | --- |
| [Relatório de bug](../../../issues/new?template=1-bug-report.yml) | Algo errado: fechou, falha visual, texto errado, menu que não responde, som faltando. |
| [Teste de configuração de PC](../../../issues/new?template=2-setup-test.yml) | Como o jogo roda no seu PC com um preset. Resultado bom ou ruim ajuda igual. |
| [Relatório de configurações](../../../issues/new?template=3-settings-report.yml) | Você mudou opções à mão e achou algo melhor, pior ou quebrado. |

### Antes de reportar

1. **Use um preset.** Opções → Gráficos → Preset: **ORIGINAL GAMECUBE** (imagem e velocidade do console), **NEXT GEN** (4K, MSAA, texturas HD) ou **MIX**. A maioria dos problemas de imagem e velocidade vem de opções feitas à mão; conte se um preset resolve o seu.
2. **Atualize o driver da placa** e feche sobreposições e gravadores que não precisa.
3. **Teste a outra API gráfica** (Direct3D 12 / Vulkan) e diga se o problema continua.
4. **Procure nos relatórios abertos.** Se o seu já está lá, acrescente seu PC e um 👍 em vez de abrir outro.

### O que mais ajuda

- Passos que fazem acontecer de novo, a partir do título ou de um save.
- Um vídeo curto ou prints. Vídeo mostra piscadas e engasgos que o print não mostra.
- Se fechou, e em qualquer outro caso se puder: **o relatório**. Na hora do problema, pause o jogo (Select) e escolha **RELATAR PROBLEMA**: o jogo guarda aquele instante como save state e abre a janela do relatório. Pelo launcher: ARQUIVOS → **RELATAR PROBLEMA**. Você escolhe a jogatina numa lista com data, hora e lugar, um save state se quiser, e conta o que houve; ele cria um .zip com os logs e as suas configurações e abre o formulário de bug preenchido: arraste o .zip para ele. Depois de uma sessão que não fechou normalmente, o próprio launcher oferece. Ficam de fora as pastas, o nome de usuário do Windows, o nome do PC e a conta do RetroAchievements; o cartão de memória só entra se você marcar. O save state é a memória do jogo naquele instante, por isso vai criptografado: só o projeto consegue abrir. À mão: o arquivo mais novo de `Profile\logs`.
- Processador, placa com versão do driver, RAM, versão do Windows, resolução e Hz.

### Nunca envie

Imagens de disco, arquivos dos discos do jogo, BIOS, chaves ou qualquer coisa que não seja sua para compartilhar. Relatórios com isso são apagados. Seus saves e prints podem.

### Como os relatórios são tratados

Todo relatório recebe uma etiqueta (`triage` → `confirmed` → `fixed in <versão>`). Os testes de PC alimentam a tabela de [configurações testadas](../README.md#configurações-testadas) e os padrões dos presets. Podemos pedir que você teste uma correção antes de ela sair.
