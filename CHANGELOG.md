# MGSTT — 2.1.17

31 December 2026

## English

A correction of 2.1.16, made of what players reported. No new options, and nothing to download again but the programs. The rest of what was planned for this version comes in the next one.

This is a beta. **Nothing was tested on a ROG Ally, a Steam Deck or an Android device**: if you have one, tell us what you see. Your saves, settings and mods are not changed by the update, and [going back to 2.1.16](docs/INSTALL-FOLDER.md) is possible.

### Fixed

- **Real-time Codec, black screen at the heliport** (issue #24): after Mei Ling is introduced the call went on over a black screen, with no picture and no captions. The area's script darkens the screen there, expecting the Codec's own. The picture, the faces and the captions now stay from the lift to Liquid's leaving.
- In those calls Snake crouches while he talks and gets up once at the end, and the controllers rest until the story gives them back: a button could free him in the middle, open the pause or start an alert, and the conversation stopped. No button skips a line of a real-time call of the story; the Codec's own screen still can (F8, or L3 + R3).
- The call just before the heliport, and one more at the end of a scene (05a), are in the real-time Codec too. The other calls that come at the end of a cutscene still open the Codec's own screen.
- **Installer, "E999 unexpected error" with an RVZ** (issue #25): a damaged RVZ, WIA, GCZ or CISO ended in that. It now says that the file is damaged and what to do (E109), and the report says where in the disc.
- **Reduced cutscenes, black pauses** (issue #17): what is left out of a scene goes by in about half the time, and V-Sync no longer slows it. There is still a short black in the longest cuts.
- With the 3D cameras, the picture through a rifle's sight came from behind Snake, and the shot did not go where the cross was.
- With the item or weapon window open over the digital camera or the binoculars, pieces of their frame no longer jump to the window's side.
- **Android**: the game starts with the whole screen, not less the system's bars. The top cut off on a Retroid Pocket 6 (issue #19) could not be reproduced here: please tell us how it is.

### Known limits

- On a ROG Ally, standing in the dock's water with the camera under it is still slow (issue #15).
- Nine Codec calls of the Spanish dub end early.
- Only twelve scenes have a reduced or a 1998 version.

## Português

Uma correção da 2.1.16, feita do que os jogadores relataram. Sem opções novas, e nada para baixar de novo além dos programas. O resto do que estava planejado para esta versão vem na próxima.

É uma beta. **Nada foi testado em ROG Ally, Steam Deck ou aparelho Android**: se você tem um, conte o que vê. A atualização não muda seus saves, ajustes e mods, e dá para [voltar à 2.1.16](docs/INSTALL-FOLDER.md).

### Corrigido

- **Codec em tempo real, tela preta no heliporto** (issue #24): depois da apresentação da Mei Ling, a chamada seguia sobre uma tela preta, sem imagem e sem legenda. O roteiro da fase escurece a tela ali, contando com a tela do próprio Codec. Agora a imagem, os rostos e as legendas ficam, do elevador até a partida do Liquid.
- Nessas chamadas o Snake agacha enquanto fala e levanta uma vez no fim, e os controles descansam até a história devolvê-los: um botão podia soltá-lo no meio, abrir a pausa ou causar um alerta, e a conversa parava. Nenhum botão pula falas numa chamada da história em tempo real; na tela do próprio Codec ainda dá (F8, ou L3 + R3).
- A chamada logo antes do heliporto e mais uma no fim de uma cena (05a) também ficam no Codec em tempo real. As outras chamadas que vêm no fim de uma cena ainda abrem a tela do próprio Codec.
- **Instalador, "E999 erro inesperado" com um RVZ** (issue #25): um RVZ, WIA, GCZ ou CISO danificado acabava nisso. Agora ele diz que o arquivo está danificado e o que fazer (E109), e o relatório diz em que ponto do disco.
- **Cenas reduzidas, pausas pretas** (issue #17): o que fica de fora de uma cena passa em cerca de metade do tempo, e o V-Sync não atrasa mais isso. Ainda há um preto curto nos cortes mais longos.
- Com as câmeras 3D, a imagem da luneta de um rifle saía de trás do Snake, e o tiro não ia aonde estava a cruz.
- Com a janela de itens ou de armas aberta sobre a câmera digital ou o binóculo, pedaços da moldura não pulam mais para o lado da janela.
- **Android**: o jogo já começa com a tela inteira, sem descontar as barras do sistema. O alto cortado num Retroid Pocket 6 (issue #19) não foi reproduzido aqui: conte como ficou.

### Limites conhecidos

- Num ROG Ally, parado na água da doca com a câmera por baixo dela, ainda fica lento (issue #15).
- Nove chamadas do Codec da dublagem espanhola terminam antes da hora.
- Só doze cenas têm versão reduzida ou de 1998.

# MGSTT — 2.1.16

30 December 2026

## English

What players reported of 2.1.15 on handheld computers and Android, and what they asked for since. Everything new that shows something on the screen is off until you turn it on.

This is a beta. It was tested on one computer, with Windows 11 and with Linux. **Nothing was tested on a ROG Ally, a Steam Deck or an Android device**: if you have one, tell us what you see. Your saves, settings and mods are not changed by the update, and [going back to 2.1.15](docs/INSTALL-FOLDER.md) is possible.

### Fixed

- On Windows, with the 3D game box installed, 2.1.15 closed when MODS > GAME was opened. It no longer does.
- Crouched beside a wall, a crate or a rail, Snake could be let into it little by little and be held there. He stops where he can still turn away.
- Lying under something with the view's button held, the right stick looked the wrong way, and the mouse and the gyro did nothing. They look as they do standing.
- A Codec call between two parts of a cutscene, as after Snake takes his mask off, ran in slow motion.
- With the PSX Spanish dub on the European disc, the DARPA chief's scene lost its sound and stopped for good. It plays to its end, and so do nine other scenes that lost their last seconds.
- With nothing in Snake's hand, the game's thread took up to twice the time it takes with a weapon up, and a punch lost pictures. On our computer the dock went from 14.1 to 6.4 ms a picture.
- At the dock's few steps and the ledge above them the 3D camera stays, where the game's fixed one used to take over.

### Sound

- The PlayStation's sounds of taking an item and of opening the inventory were cut short or out of tune. They, and 114 other sound numbers, are made anew.
- The PlayStation voices have the guards' right cries. They are downloaded again, about 820 MB; the effects are a pack of their own now, 24 MB, so the next correction of a sound is a small one.

### New options, all in MODS

- **Clean briefing**: the mission briefing without the lines, the band and the bars of its tape.
- The view of the **cameras**, the **claymores'** area and the **throw guide** each have an opacity and one of five colours. A claymore of yours keeps its mark after it is laid.
- With the 3D cameras, items can be **shown higher**, **glow** a little and **stand still**, each on its own. The light and the ring that 2.1.15 put on them are gone.
- The versions of a scene are called **1998**, **2004** and **2004 (Reduced)**.

### Tests: what passed and what is missing (30 December 2026, 2 pm in Brazil)

This beta went out **before its final round of tests was finished**. How it really stands, with the files here:

- **Passed on Windows, the four editions, with the game modules from here put in our test installations:** crouched against a wall, the item and inventory sounds, the clean briefing opening, and opening MODS > GAME with the 3D box.
- **Passed on Linux** (Ubuntu inside Windows): the American, European and Japanese editions, played from a save.
- **Failed on Linux, the Korean edition:** the weapon wheel did not open in the test. The computer was overloaded and the area was slow to open; we think that is why, but we have not repeated it yet.
- **AppImage: not approved.** It downloaded the extra content, but the test stopped on a mistake of its own, before the files were checked and the game opened.
- **Updating from 2.1.15 with the launcher, and going back to it: not tested yet** with the files here, in any edition. Keep a copy of the `Profile` folder (saves and settings) before you update.
- **New install:** with the Korean edition the programs installed are the ones here; its content and opening the game are still to be checked. Not tested yet with the other three.
- **Android:** the test on a virtual tablet is still running, with no result.
- **Steam Deck, ROG Ally and a real Android device:** not tested.

The tests go on, and this text will be updated with what they give, failures included.

### Known limits

- Nine Codec calls of the Spanish dub end early.
- The gyro was not tested, and neither were the colours of the cameras' view and of the throw guide beyond a look at them.
- Aiming while lying down, and the call within a cutscene, were tested in play on Linux only.
- What a player told of the scenes' versions and the soundtrack (issue #17) and the top of the screen cut on a phone (issue #19) are still open.
- Only twelve scenes have a reduced or a 1998 version.

## Português

O que os jogadores relataram da 2.1.15 em consoles portáteis e no Android, e o que pediram desde então. Tudo de novo que mostra algo na tela vem desligado.

É uma beta. Foi testada em um computador, com Windows 11 e com Linux. **Nada foi testado em ROG Ally, Steam Deck ou aparelho Android**: se você tem um, conte o que vê. A atualização não muda seus saves, ajustes e mods, e dá para [voltar à 2.1.15](docs/INSTALL-FOLDER.md).

### Corrigido

- No Windows, com a caixa 3D do jogo instalada, a 2.1.15 fechava ao abrir MODS > JOGO. Não fecha mais.
- Agachado junto de uma parede, caixa ou grade, o Snake podia entrar nela aos poucos e ficar preso. Agora ele para onde ainda consegue se virar.
- Deitado debaixo de algo com o botão de mira apertado, o analógico direito olhava para o lado errado, e o mouse e o giroscópio não faziam nada. Agora olham como em pé.
- Uma chamada do Codec entre duas partes de uma cena, como depois de o Snake tirar a máscara, andava em câmera lenta.
- Com a dublagem espanhola do PSX no disco europeu, a cena do chefe da DARPA perdia o som e parava de vez. Ela vai até o fim, e também outras nove cenas que perdiam os últimos segundos.
- Com a mão vazia, o jogo levava até o dobro do tempo por quadro que leva com uma arma, e um soco perdia quadros. No nosso computador a doca foi de 14,1 para 6,4 ms por quadro.
- Nos poucos degraus da doca e na borda acima deles a câmera 3D continua, onde antes a fixa do jogo tomava o lugar.

### Som

- Os sons do PlayStation de pegar um item e de abrir o inventário saíam cortados ou desafinados. Eles, e outros 114 números de som, foram refeitos.
- As vozes do PlayStation trazem os gritos certos dos guardas. Elas são baixadas de novo, cerca de 820 MB; os efeitos agora são um pacote à parte, de 24 MB, e a próxima correção de som será pequena.

### Opções novas, todas em MODS

- **Briefing limpo**: o briefing da missão sem as linhas, a faixa e as barras da fita.
- A visão das **câmeras**, a área das **claymores** e o **guia de arremesso** têm, cada um, opacidade e uma de cinco cores. A claymore que você põe continua marcada.
- Com as câmeras 3D, os itens podem ficar **mais altos**, **brilhar** um pouco e **ficar parados**, cada coisa por si. A luz e o aro que a 2.1.15 punha neles saíram.
- As versões de uma cena se chamam **1998**, **2004** e **2004 (Reduzida)**.

### Testes: o que passou e o que falta (30/12/2026, 14h)

Esta beta saiu **antes de terminar a rodada final de testes**. O estado real, com os arquivos daqui:

- **Passou no Windows, nas quatro edições, com os módulos do jogo daqui colocados nas nossas instalações de teste:** agachado contra a parede, sons de item e inventário, abertura do briefing limpo, e abrir MODS > JOGO com a caixa 3D.
- **Passou no Linux** (Ubuntu dentro do Windows): edições dos EUA, da Europa e do Japão, jogadas a partir de um save.
- **Reprovado no Linux, edição coreana:** a roda de armas não abriu no teste. O computador estava sobrecarregado e a fase demorou a abrir; achamos que foi isso, mas ainda não repetimos.
- **AppImage: sem aprovação.** Baixou o conteúdo extra, mas o teste parou por um erro do próprio teste, antes de conferir os arquivos e abrir o jogo.
- **Atualizar da 2.1.15 pelo launcher e voltar a ela: ainda não testado** com os arquivos daqui, em nenhuma edição. Guarde uma cópia da pasta `Profile` (saves e ajustes) antes de atualizar.
- **Instalar do zero:** na edição coreana os programas instalados conferem com os daqui; falta conferir o conteúdo e abrir o jogo. Nas outras três, ainda não testado.
- **Android:** o teste no tablet virtual ainda está em andamento, sem resultado.
- **Steam Deck, ROG Ally e aparelho Android de verdade:** não testados.

Os testes continuam, e este texto será atualizado com o que der, inclusive o que reprovar.

### Limites conhecidos

- Nove chamadas do Codec da dublagem espanhola terminam antes da hora.
- O giroscópio não foi testado, e as cores da visão das câmeras e do guia de arremesso só foram vistas, não medidas.
- A mira deitado e a chamada dentro de uma cena foram testadas em jogo só no Linux.
- O que um jogador contou das versões das cenas e da trilha (issue #17) e o alto da tela cortado em um telefone (issue #19) continuam em aberto.
- Só doze cenas têm versão reduzida ou de 1998.

# MGSTT — 2.1.15

29 December 2026

## English

Mostly a maintenance version, with what players asked for since 2.1.14. Everything new that shows something on the screen is off until you turn it on.

This is a beta. It went out after a shorter round of final tests than we had planned; the whole round goes with 2.1.16. What was not tested, and what we know is missing, is under **Known limits** below. Your saves and settings are not changed by the update, and [going back to 2.1.14](docs/INSTALL-FOLDER.md) is possible.

### Codec

- A call that rings is answered with **Select** (View on an Xbox controller, Create on a PlayStation one), as in the original, or with whatever button you gave the Codec. It used to open our menu over the call. With no call ringing Select opens the menu as before.
- **Auto-answer Codec calls**, in GAME > GAMEPLAY: every call is answered by itself, in the real-time Codec or in the game's own, whichever you use.
- With the real-time Codec, a scene of the story or the way out of an area reached while somebody was talking could leave a black screen for good, or a Codec screen that would not close. Now the call goes on in the Codec's own screen, and the scene or the area comes when it ends.

### Controls

- In the first person view the right stick turned the view the wrong way: right looked left, and up looked down. It now looks where it is pushed. **Invert X axis** and **Invert Y axis**, in CONTROLS, turn both sticks and the mouse round for those who want it.
- Walking crouched, Snake no longer goes into crates, barrels and rails that stop him standing.
- A short tap on the weapon wheel's own button or key swaps the weapon with the one he held before, or with none, as the game's own does.

### Camera

- Hanging from a rail, the 3D cameras stay yours: behind Snake, with all of him in the picture, and the right stick turns them. The game's fixed camera used to take over until he was up or down. The original camera is as it was.

### In the field

Five aids, each on its own, the first four in MODS > GAMEPLAY AND INTERFACE:

- **Item lights**: with the 3D cameras, a soft light on the items there to be taken, where the camera sees them.
- **Throw guide**: where a grenade held ready will go, come down and stop.
- **Claymore guide**: where the mine will lie, which way it faces and what sets it off.
- **Snake's outline**: with the 3D cameras, his own outline where something hides him.
- **Crawl in third person**, in MODS > CAMERA: in ducts and under things the 3D camera stays behind him, low down, while there is room for it.

### Cutscenes

- In the DEMO THEATER, Y (Triangle) on a card changes the version its scenes play in - original, reduced or 1998 - without touching the choice made for the story.
- The menu says which scenes have other versions, and that the choice can be changed at any moment of the story. If the version you chose cannot play, the log says why.

### Sound

- Some of the guards' cries among the PlayStation voices were other characters': "Huh?" was Ocelot's, "Hmm" was Meryl's, hurt, and "Take this!" Sniper Wolf's. The game's own are heard there until the pack of voices has the guards'.
- **Music now**, under the Classic OST mod in SOUND: whether the music you are hearing is the PlayStation's or The Twin Snakes'.
- The **Classic OST** mod v1.4, by AfroJackX, comes whole. Its 27 pieces of music that both discs share were missing from our pack since the beginning, and the Cargo Dock, the alert and other places played The Twin Snakes' music with the mod on. It is 88 MB more to download: by the launcher on Windows, on the EXTRA CONTENT page elsewhere. A few places the mod has no music for still play the game's own.
- With the VR Missions or another character installed, music and movies were read faster than the disc drive did. They are back at its speed.

### Performance

- The ready-made sets of options know the ROG Ally, the Legion Go, the Claw and other handheld computers, and choose what fits their screen and the memory their graphics share, as they do for the Steam Deck. They used to ask 4K of them.
- Less work for the processor where there is much on the screen. At the dock, the heaviest place we measured, it is busy 59% of the time instead of 78% on the computer we test with. A ROG Ally should gain there too, but we have none to measure it on.

### Fixed

- With **Light and shadows** on, parts of the life bar, the map and the item boxes could go dark for an instant when the camera turned: the shadows of the scene fell over them.
- An update that was cut short (the computer turned off, the launcher closed) while the files were being changed could leave the launcher unable to update again. It is now finished, or undone, by itself the next time the launcher starts.
- In four languages some of the launcher's texts were cut or ran over one another. All of them now fit.
- Computers with a processor without AVX2 (most from before 2013, and some cheaper ones after) can run the game: the launcher downloads the module made for them. We have no such computer: tell us if yours is one.
- Linux and Android: disc images in WIA format open.
- On the EXTRA CONTENT page (Linux, Steam Deck, Android, RecompLauncher) an update downloads only the packs that changed, and not the whole group again.
- A damaged disc image is refused with a message, on every system, and a damaged memory card, mod or patch no longer takes the game down with it.

### Known limits

- The new aids (item lights, guides, outline, crawling), the camera while hanging, the weapon wheel's tap and the theater's versions were tested at length on the American disc, and most of them on the Japanese one. On the European one and with the Korean patch they had only a short test.
- The pack of PlayStation voices with the guards' right cries is not on the server yet. Until it is, the game's own are heard in their place.
- Only twelve scenes have a reduced or a 1998 version, the first of them Meryl's escape. The Dock's have none.
- Nothing was tested on a ROG Ally or another handheld computer. Its own work is for 2.1.16.
- Once, in one test, the picture was out of its place for a single frame when the camera was switched. We could not make it happen again.

### Behind it

- The program's log and the launcher say which version, and which commit of the source, they were made from.
- Everything is tested without a disc by one command, `tests/run.py`, and the same source gives the same program, byte for byte, in whatever folder it is built.

## Português

Uma versão principalmente de manutenção, com o que os jogadores pediram depois da 2.1.14. Tudo o que é novo e aparece na tela vem desligado.

Esta é uma versão beta. Ela saiu depois de uma rodada final de testes menor do que a planejada; a rodada inteira fica para a 2.1.16. O que não foi testado, e o que sabemos que falta, está em **Limites conhecidos**, mais abaixo. A atualização não muda os seus saves nem os seus ajustes, e dá para [voltar à 2.1.14](docs/INSTALL-FOLDER.md).

### Codec

- Uma chamada que toca é atendida com o **Select** (View no controle de Xbox, Create no de PlayStation), como no original, ou com o botão que você tiver dado ao Codec. Antes ele abria o nosso menu por cima da chamada. Sem chamada tocando, o Select abre o menu como sempre.
- **Atender chamadas automaticamente**, em JOGO > JOGABILIDADE: toda chamada é atendida sozinha, no Codec em tempo real ou no do próprio jogo, o que você usar.
- Com o Codec em tempo real, chegar a uma cena da história ou à saída de uma área com alguém falando podia deixar a tela preta para sempre, ou uma tela do Codec que não fechava. Agora a chamada continua na tela do próprio Codec, e a cena ou a área vem quando ela acaba.

### Controles

- Na visão em primeira pessoa o analógico direito virava para o lado errado: a direita olhava para a esquerda, e para cima olhava para baixo. Agora ele olha para onde é empurrado. **Inverter eixo X** e **Inverter eixo Y**, em CONTROLES, trocam os dois analógicos e o mouse para quem quiser.
- Andando agachado, o Snake não entra mais em caixas, barris e grades que o param em pé.
- Um toque curto no botão ou na tecla próprios da roda de armas troca a arma pela que ele tinha antes, ou por nenhuma, como o do próprio jogo.

### Câmera

- Pendurado numa grade, as câmeras 3D continuam suas: atrás do Snake, com ele inteiro na imagem, e o analógico direito as gira. Antes a câmera fixa do jogo tomava o lugar até ele subir ou descer. A câmera original está como era.

### Em campo

Cinco ajudas, cada uma por si, as quatro primeiras em MODS > GAMEPLAY E INTERFACE:

- **Luz nos itens**: com as câmeras 3D, uma luz suave nos itens que dá para pegar, onde a câmera os vê.
- **Guia de arremesso**: por onde uma granada pronta vai passar, bater e parar.
- **Guia da Claymore**: onde a mina vai ficar, para onde aponta e o que a dispara.
- **Contorno do Snake**: com as câmeras 3D, o contorno dele próprio onde algo o esconde.
- **Rastejar em terceira pessoa**, em MODS > CÂMERA: em dutos e embaixo de objetos a câmera 3D fica atrás dele, perto do chão, enquanto houver espaço.

### Cenas

- No DEMO THEATER, Y (Triângulo) sobre um cartão troca a versão em que as cenas dele tocam - original, reduzida ou 1998 - sem mexer na escolha feita para a história.
- O menu diz quais cenas têm outras versões, e que a escolha pode mudar a qualquer momento da história. Se a versão escolhida não puder tocar, o registro diz por quê.

### Som

- Alguns gritos dos guardas entre as vozes do PlayStation eram de outros personagens: "Huh?" era do Ocelot, "Hmm" era da Meryl ferida e "Take this!" da Sniper Wolf. Ali se ouvem os do próprio jogo até o pacote de vozes ter os dos guardas.
- **Música de agora**, embaixo do mod Classic OST em SOM: se a música que você está ouvindo é a do PlayStation ou a do The Twin Snakes.
- O mod **Classic OST** v1.4, de AfroJackX, vem inteiro. As 27 músicas dele que os dois discos dividem faltavam no nosso pacote desde o começo, e a doca, o alerta e outros lugares tocavam a música do The Twin Snakes com o mod ligado. São 88 MB a mais para baixar: pelo launcher no Windows, pela página CONTEÚDO EXTRA nos outros. Alguns lugares para os quais o mod não tem música continuam com a do próprio jogo.
- Com as VR Missions ou outro personagem instalado, músicas e filmes eram lidos mais rápido do que o leitor de discos lia. Voltaram à velocidade dele.

### Desempenho

- Os conjuntos prontos de opções conhecem o ROG Ally, o Legion Go, o Claw e outros computadores portáteis, e escolhem o que cabe na tela deles e na memória que a placa de vídeo divide, como já faziam no Steam Deck. Antes pediam 4K a eles.
- Menos trabalho para o processador onde há muita coisa na tela. Na doca, o lugar mais pesado que medimos, ele fica ocupado 59% do tempo em vez de 78% no computador em que testamos. Um ROG Ally também deve ganhar ali, mas não temos um para medir.

### Corrigido

- Com **Luz e sombras** ligadas, partes da barra de vida, do mapa e das caixas de itens podiam escurecer por um instante quando a câmera girava: as sombras da cena caíam por cima deles.
- Uma atualização interrompida (computador desligado, launcher fechado) durante a troca dos arquivos podia deixar o launcher sem conseguir atualizar de novo. Agora ela é terminada, ou desfeita, sozinha na próxima vez que o launcher abre.
- Em quatro idiomas, alguns textos do launcher ficavam cortados ou uns por cima dos outros. Agora todos cabem.
- Computadores com processador sem AVX2 (a maioria dos anteriores a 2013 e alguns mais simples depois) conseguem rodar o jogo: o launcher baixa o módulo feito para eles. Não temos um computador assim: avise se o seu for.
- Linux e Android: imagens de disco no formato WIA abrem.
- Na página CONTEÚDO EXTRA (Linux, Steam Deck, Android, RecompLauncher), uma atualização baixa só os pacotes que mudaram, e não o grupo inteiro de novo.
- Uma imagem de disco estragada é recusada com um aviso, em todos os sistemas, e um memory card, mod ou patch estragado não derruba mais o jogo.

### Limites conhecidos

- As ajudas novas (luz nos itens, guias, contorno, rastejar), a câmera pendurado, o toque na roda de armas e as versões no teatro foram bem testados no disco americano, e a maioria deles no japonês. No europeu e com o patch coreano tiveram só um teste curto.
- O pacote de vozes do PlayStation com os gritos certos dos guardas ainda não está no servidor. Até lá, no lugar deles se ouvem os do próprio jogo.
- Só doze cenas têm versão reduzida ou de 1998, a primeira delas a fuga da Meryl. As da doca não têm.
- Nada foi testado num ROG Ally nem em outro computador portátil. O trabalho próprio dele fica para a 2.1.16.
- Uma vez, num teste, a imagem saiu do lugar por um único quadro na troca de câmera. Não conseguimos fazer acontecer de novo.

### Por trás

- O registro do programa e o launcher dizem de que versão, e de que commit da fonte, foram feitos.
- Tudo é testado sem disco por um comando só, `tests/run.py`, e a mesma fonte dá o mesmo programa, byte a byte, em qualquer pasta onde for montada.

# MGSTT — 2.1.14

28 December 2026

## English

### VR Missions

- The title screen, the mission list, and the MISSION COMPLETE and MISSION FAILED windows are new, drawn in high resolution with the colours of the original. There are six dark, animated backgrounds to choose from, and they can change by themselves.
- The menu after START works as on the PlayStation: its rows open with your progress, and OPTIONS and EXTRA do what they say. The original's MOVIES, PHOTO and ALBUM are not included.
- Being seen never ends in a game over: the mission offers to start again. Only dying gives one, and CONTINUE goes straight back to the same mission. Leaving a mission goes straight back to its row in the list.
- Snake arrives and leaves as in the original. The cigarette (with its smoke), the lasers, the rows of red lamps, the glass that takes three shots, the steam, and the targets that burst into pieces are there.
- The sounds of the original that were missing are in, among them the giant's steps, cries and fall.
- Standing or crouched, no one goes through a low passage any more: Snake and Ocelot have to crawl. The Ninja climbs onto what he jumps at. The surveillance cameras that hung in the air are on their walls.

### New options (MODS), each with its own preview

- **Detection marks**: a white mark towards the guard who begins to notice Snake, stronger as he does, red once he sees him.
- **Camera cones**: what the security cameras really see, in soft red on the floor, stopped by the walls.
- **Modern SAVE** and **modern LOAD**: each list, the modern one or the game's own.

### Game

- The life bar, the map and the item boxes stay on the screen during and after a live Codec call, on both discs. So does the ALERT panel when an alert interrupts the call.
- The live Codec answers by itself only the calls that cannot be refused. After an alert the call rings again.
- The live Codec shows the HD faces too.
- LANGUAGE > Codec screen (CENTERED; CENTERED, LARGER) did nothing. It now moves the full-screen Codec, with the live Codec on or off. Reported on Reddit.
- What you choose in the game's own OPTIONS (vibration, blood, radar, controls) now holds, also after loading a save. In the European edition the choice was undone as soon as the screen closed; in the other three, each save brought its own options back.
- Answering NO in the LOAD list goes back to the ten rows, without a flash of the original list.
- Closing the game no longer shows a message meant for phones for an instant.
- On the loading bar Snake no longer runs on the spot.
- The developer saves are inside the program and work in every edition.
- Choosing who you play as moved to the secret menu, and no option is in both menus.

## Português

### Missões VR

- A tela de título, a lista de missões e as janelas MISSÃO CUMPRIDA e MISSÃO FALHOU são novas, em alta resolução e com as cores do original. Há seis fundos escuros e animados para escolher, e eles podem trocar sozinhos.
- O menu depois do START funciona como no PlayStation: as linhas abrem conforme o progresso, e OPÇÕES e EXTRA fazem o que dizem. FILMES, FOTO e ÁLBUM do original não estão incluídos.
- Ser visto nunca dá game over: a missão oferece repetir. Só morrer dá, e CONTINUAR volta direto à mesma missão. Sair de uma missão volta direto à linha dela na lista.
- O Snake chega e vai embora como no original. Estão lá o cigarro (com a fumaça), os lasers, as fileiras de lâmpadas vermelhas, o vidro que aguenta três tiros, o vapor e os alvos que estouram em pedaços.
- Entraram os sons do original que faltavam, entre eles os passos, os gritos e a queda do gigante.
- Em pé ou agachado, ninguém mais atravessa uma passagem baixa: Snake e Ocelot têm de se arrastar. O Ninja sobe nos lugares para onde pula. As câmeras de vigilância que ficavam no ar estão presas nas paredes.

### Opções novas (MODS), cada uma com a sua prévia

- **Marcas de detecção**: uma marca branca na direção do guarda que começa a perceber o Snake, mais forte conforme ele percebe, e vermelha quando ele vê.
- **Campo de visão das câmeras**: o que as câmeras de segurança veem de verdade, em vermelho suave no chão, parando nas paredes.
- **SAVE moderno** e **LOAD moderno**: cada lista, a moderna ou a original do jogo.

### Jogo

- A barra de vida, o mapa e as caixas de itens ficam na tela durante e depois de uma chamada do Codec ao vivo, nos dois discos. O quadro ALERTA também, quando um alerta interrompe a chamada.
- O Codec ao vivo só atende sozinho as chamadas que não dá para recusar. Depois de um alerta, a chamada toca de novo.
- O Codec ao vivo também mostra os rostos em HD.
- IDIOMA > Tela do Codec (CENTRALIZADO; CENTRALIZADO, MAIOR) não fazia nada. Agora muda o Codec em tela cheia, com o Codec ao vivo ligado ou desligado. Avisado no Reddit.
- O que você escolhe nas OPÇÕES do próprio jogo (vibração, sangue, radar, controles) agora vale, também depois de carregar um save. Na edição europeia a escolha era desfeita assim que a tela fechava; nas outras três, cada save trazia de volta as opções dele.
- Responder NÃO na lista de carregar volta às dez linhas, sem piscar a lista original.
- Fechar o jogo não mostra mais, por um instante, um aviso feito para celular.
- Na barra de carregamento, o Snake não corre mais parado.
- Os saves de desenvolvedor estão dentro do programa e funcionam em todas as edições.
- A escolha do personagem foi para o menu secreto, e nenhuma opção está nos dois menus.

# MGSTT — 2.1.13

28 December 2026

## English

- The EXTRA CONTENT page inside the game (RecompLauncher, Linux, Steam Deck, Android) brings the new content too: VR Missions, the 1998 scenes and suit, the PS1 voices and soundtrack, the Spanish dub, Brazilian Portuguese, the camera mod, the HD textures and the rest. It asked for a list that is no longer on the server, so it could not download anything.
- The page takes only the list this version was made with, held to its SHA-256, as the launcher does.
- What an earlier version had put in place and the new packs no longer have goes away, with the folders it leaves empty. Files of your own are not touched.
- On Windows, removing an item of the page now removes its files too (it only forgot them before).
- The Linux and Android packages are back; the last ones were of 2.1.9.
- With the Windows installer and launcher, 2.1.12 had already brought the content: nothing else changes there.

## Português

- A página CONTEÚDO EXTRA, dentro do jogo (RecompLauncher, Linux, Steam Deck, Android), também traz o conteúdo novo: Missões VR, cenas e roupa de 1998, vozes e trilha do PS1, dublagem em espanhol, português do Brasil, mod de câmera, texturas HD e o resto. Ela pedia uma lista que não está mais no servidor, e por isso não baixava nada.
- A página só aceita a lista com que esta versão foi feita, conferida pelo SHA-256, como o launcher faz.
- O que uma versão anterior tinha posto no lugar e os pacotes novos não têm mais sai, junto com as pastas que ficam vazias. Os seus arquivos não são tocados.
- No Windows, remover um item da página agora apaga os arquivos dele também (antes ela só os esquecia).
- Voltam os pacotes do Linux e do Android, que não saíam desde a 2.1.9.
- Com o instalador e o launcher do Windows, a 2.1.12 já tinha trazido o conteúdo: ali nada mais muda.

# MGSTT — 2.1.12

27 December 2026

## English

- The public Windows FULL content includes the optional 1998-inspired reconstructed cinematics: 12 scenes comprising 21 components. Their availability in-game has been confirmed by the maintainer.
- The launcher now also brings the game's content up to date (mods, voices, scenes, textures), not only the program. Before this, a player who had installed an earlier version received the new program and kept the old content.
- It says how much there is to download and starts only when you press the button. You can play while it downloads; the files change places with the game closed.
- Only what is missing or changed is downloaded. A stopped download goes on from where it was. Your discs are not asked for again.
- Every file is checked by SHA-256 before it is put in place. If something fails, or the power goes, everything goes back to how it was.
- Saves, settings, your own mods and your controller mappings are not touched. A file of ours that you had changed is kept in `update\content-kept`.
- A file of the installed version that is missing is offered again by CHECK.
- The installer downloads the full content set again (2.1.11's fetched only a small part of it).
- The game itself is the one of 2.1.11, and its menu still says so.
- Not included yet: the EXTRA CONTENT page (RecompLauncher, Linux, Android) still asks for the earlier content list.

## Português

- O conteúdo FULL público para Windows inclui as cinematics opcionais reconstruídas inspiradas em 1998: 12 cenas compostas por 21 partes. A disponibilidade dentro do jogo foi confirmada pelo mantenedor.
- O launcher agora também atualiza o conteúdo do jogo (mods, vozes, cenas, texturas), não só o programa. Antes, quem tinha uma versão anterior instalada recebia o programa novo e ficava com o conteúdo antigo.
- Ele diz quanto há para baixar e só começa quando você aperta o botão. Dá para jogar enquanto baixa; os arquivos trocam de lugar com o jogo fechado.
- Só é baixado o que falta ou mudou. Um download parado continua de onde estava. Os discos não são pedidos de novo.
- Cada arquivo é conferido por SHA-256 antes de ir para o lugar. Se algo falhar, ou faltar luz, tudo volta a ser como era.
- Saves, ajustes, seus próprios mods e seus mapeamentos de controle não são tocados. Um arquivo nosso que você tinha mudado fica guardado em `update\content-kept`.
- Um arquivo da versão instalada que sumiu é oferecido de novo pelo VERIFICAR.
- O instalador volta a baixar o conteúdo completo (o da 2.1.11 trazia só uma parte pequena).
- O jogo em si é o da 2.1.11, e o menu dele continua mostrando esse número.
- Ainda não incluído: a página CONTEÚDO EXTRA (RecompLauncher, Linux, Android) continua pedindo a lista de conteúdo anterior.

# MGSTT — VR24 / 2.1.11 release candidate

27 December 2026

## English

Our biggest beta milestone yet. What began as a Brazilian Portuguese translation for the emulated original game has grown into a native PC recompilation project. Our goal is to preserve the original experience while giving players meaningful options for a more modern presentation and gameplay.

This is a development changelog, not a binary release announcement. The full development build has been validated locally; individual optional assets remain subject to their respective rights and distribution terms. Publication of this changelog does not mean that a new downloadable release is available.

### VR Missions
- Dedicated VR Missions mode with 300 missions and mission-specific success and failure conditions.
- Dedicated selection of Snake, Gray Fox, Revolver Ocelot and Psycho Mantis, with character-specific mechanics.
- Playable alternative characters are limited to VR Missions, preserving Snake's role in the campaign and its cinematics.
- Separate VR entry, mission selection, pause and return-to-campaign flow.
- Native achievements and mission progress tracking; additional RetroAchievements integration remains under review.

### Gameplay and controls
- Modern movement and camera options, including third-person and over-the-shoulder viewpoints.
- Crouch/prone movement and revised combat, cover and aiming controls.
- Manual cover option for modern camera modes.
- Improved weapon selection wheel, directional shortcuts and camera switching.
- Improved transitions through ducts, stairs, doors and elevators.
- Camera framing corrections near walls and corners.
- Classic gameplay remains available alongside modern options.

### Presentation and cinematics
- DirectX 12 and Vulkan rendering, high-resolution output and native 60 FPS support.
- Optional HD textures, PSX HD and NEXT GEN presentation presets.
- Twelve optional 1998-inspired reconstructed scenes, comprising 21 components.
- Improved widescreen framing and camera transitions.
- Updated menus, classic PSX-inspired presentation, and additional visual options.
- Native 60 FPS cinematics remain independent of the retired CG60 package.

### Audio and localization
- Optional English PS1 voice restoration: 2,848 of 2,900 cinematic dialogue entries matched; unmatched material retains the original Twin Snakes audio.
- 374 sound-effect replacements in the development build.
- Expanded Spanish dialogue coverage across both discs, with the ten Otacon lines restored through local import from a compatible Spanish PS1 disc.
- Fixed a crash involving Brazilian Portuguese text combined with Spanish voices.
- Brazilian Portuguese translation and adaptation, alongside English, French, German, Italian, Spanish, Japanese and Korean support.
- Additional listening and native-speaker feedback remain welcome; restoration coverage is not complete.

### Launcher, installation and updates
- Four supported editions: USA, PAL, Japan and Korea (compatible Korean patch).
- Automatic edition detection from the player's own discs.
- Version-specific manifest pinned by SHA-256; reject mismatched release data.
- Resume interrupted downloads and recover from damaged cached parts.
- Identify missing parts in installation errors.
- Retry temporarily locked destinations without discarding downloaded data.
- Upgrade path retaining regular saves and settings and preserving the previous installation for recovery.
- Local import of the restored Otacon dialogue.
- Removed unused CG60 package from the new configuration.
- Old quick-save states may require the corresponding previous game version.

### Testing and platform status
- All four editions passed automated offline installer/game checks and maintainer-reported manual offline tests.
- 300 VR missions exercised with success and failure conditions across the four editions.
- 432 successful game checks recorded across the VR22–VR24 validation round; this is not a claim of zero bugs.
- PAL full development installation completed through real internet downloads and passed layout verification; the maintainer subsequently confirmed that it worked.
- USA minimal internet installation also passed layout verification.
- Network failure, resume, checksum, recovery and PAL upgrade scenarios tested. Internet installation of the remaining full regional variants is not yet independently verified.
- Experimental Linux and Android builds tested in WSL and a virtual Android device. Physical Steam Deck and Android hardware performance still requires validation.
- A small team and limited human testing mean that community bug reports remain important.

### Distribution and credits
This unofficial project requires the player's own legitimate game files. Source code and authorized original contributions are separate from proprietary or third-party assets. Optional restoration features describe the development build, not a promise that all corresponding assets may be redistributed. Respect the original rights holders, community mod authors and license notices. Report bugs without uploading game dumps, proprietary assets, credentials or private logs.

---

## Português (Brasil)

Nosso maior marco beta até agora. O projeto nasceu como uma tradução brasileira para o jogo executado em emulador e evoluiu para uma recompilação nativa de PC. Queremos preservar a experiência original e oferecer opções modernas de apresentação e jogabilidade.

Este documento registra as mudanças da build em desenvolvimento; não anuncia a disponibilidade de um novo instalador público. A FULL foi validada localmente, e os conteúdos opcionais continuam sujeitos às permissões e licenças correspondentes.

### VR Missions
- Modo dedicado com 300 missões, objetivos e condições de vitória e derrota.
- Snake, Gray Fox, Revolver Ocelot e Psycho Mantis selecionáveis nas VR Missions, com mecânicas próprias.
- Personagens alternativos restritos às VR Missions, preservando Snake na campanha e nas cinematics.
- Seleção de missões, pausa, retorno à campanha e acompanhamento de progresso.
- Conquistas nativas; integração adicional com RetroAchievements em revisão.

### Jogabilidade e controles
- Movimento moderno, câmeras em terceira pessoa e sobre o ombro.
- Movimentação agachado/deitado e ajustes de combate, cobertura e mira.
- Cobertura manual nas câmeras modernas.
- Roda de armas, atalhos direcionais e alternância de câmera aprimorados.
- Transições por dutos, escadas, portas e elevadores revisadas.
- Correções de enquadramento junto a paredes e cantos.
- Opções clássicas preservadas.

### Gráficos e cinematics
- DirectX 12 e Vulkan, altas resoluções e suporte nativo a 60 FPS.
- Texturas HD opcionais e presets PSX HD e NEXT GEN.
- Doze cenas opcionais inspiradas em 1998, compostas por 21 partes.
- Melhor enquadramento widescreen e transições de câmera.
- Menus atualizados, apresentação clássica inspirada no PSX e opções visuais adicionais.
- Cinematics nativas a 60 FPS independentes do pacote CG60 retirado.

### Áudio e localização
- Restauração opcional de vozes inglesas do PS1: 2.848 de 2.900 entradas de diálogo cinematográfico correspondentes; o restante mantém o áudio original do Twin Snakes.
- 374 substituições de efeitos sonoros na build em desenvolvimento.
- Dublagem espanhola expandida nos dois discos; dez falas do Otacon restauradas por importação local de disco espanhol compatível do PS1.
- Correção do fechamento do jogo ao combinar texto PT-BR e vozes espanholas.
- Tradução e adaptação brasileira e suporte a inglês, francês, alemão, italiano, espanhol, japonês e coreano.
- Ainda há trechos de áudio a revisar e espaço para feedback de falantes nativos.

### Instalador e atualizações
- Compatibilidade com USA, PAL, Japão e Coreia (patch coreano compatível).
- Reconhecimento automático dos discos legítimos do jogador.
- Manifesto específico por versão, com verificação SHA-256.
- Retomada de downloads interrompidos e recuperação de cache corrompido.
- Mensagens indicando partes ausentes.
- Recuperação quando a pasta de destino está temporariamente bloqueada.
- Atualização preservando saves normais, configurações e instalação anterior.
- Importação local das falas restauradas do Otacon.
- Remoção do pacote CG60 sem uso na nova configuração.
- Estados rápidos antigos podem exigir a versão anterior correspondente.

### Homologação
- Quatro regiões aprovadas em verificações automatizadas offline e testes manuais offline relatados pelo mantenedor.
- 300 missões VR exercitadas com condições de vitória e derrota nas quatro regiões.
- 432 verificações de jogo aprovadas na rodada VR22–VR24; não significa ausência total de bugs.
- Instalação PAL FULL pela internet concluída, com verificação de integridade e confirmação manual de funcionamento.
- Instalação mínima USA pela internet aprovada.
- Testes de falhas de rede, retomada, hashes, recuperação e atualização PAL concluídos. As instalações FULL das outras regiões pela internet ainda não foram verificadas independentemente.
- Linux e Android experimentais testados no WSL e dispositivo Android virtual. Steam Deck e aparelhos Android reais ainda precisam de homologação.
- Somos uma equipe pequena; os relatos da comunidade são essenciais.

### Distribuição e créditos
Projeto não oficial. Utilize os arquivos legítimos dos seus próprios jogos. Código-fonte e contribuições autorizadas não equivalem a permissão para redistribuir conteúdo proprietário ou mods de terceiros. As funcionalidades opcionais descritas pertencem à build em desenvolvimento. Respeite os créditos e licenças de cada autor. Não envie dumps, assets proprietários, credenciais ou logs privados nos relatos de bugs.
