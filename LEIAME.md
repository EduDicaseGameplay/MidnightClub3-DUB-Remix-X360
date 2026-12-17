# Midnight Club 3: DUB Edition Remix no Xbox 360

Meu port nativo de Midnight Club 3: DUB Edition Remix (Xbox original, versão americana) para Xbox 360 com RGH/JTAG. [Read in English](README.md).

Não é emulador nem retrocompatibilidade. O código x86 do jogo é traduzido para C++ num PC e compilado para o processador PowerPC do 360, com o kernel do Xbox, o Direct3D 8 e o DirectSound refeitos sobre as bibliotecas do próprio 360. O resultado é um `default.xex` de verdade, gerado a partir da sua cópia do jogo.

**Nada do jogo aqui.** Este repositório não tem arquivos do jogo, XEX pronto nem SDK. Você precisa da sua própria cópia do jogo e de instalar as ferramentas. O código gerado e o XEX contêm o código do jogo, então não os compartilhe.

## O que há de novo nesta versão

A versão mais fluida até agora, principalmente quando você está colado ou do lado dos adversários da corrida:

- O jogo agora é desenhado em 1280x720 de verdade. Antes era desenhado em 720x480 e só esticado no fim. Placas, letreiros, prédios, carros e o minimapa ficam bem mais nítidos, com o mesmo fps no meu console.
- O mixer de som ficou mais leve: os sons de motor, trânsito e efeitos (mono) são misturados com conta inteira e vetorial, quatro amostras de cada vez. Perto dos adversários, onde tocam de 30 a 50 sons ao mesmo tempo, o mixer agora segura a trava do som cerca de um terço do tempo de antes.
- O jogo não fica mais esperando o som: o mixer passa a trava direto para o jogo entre um som e outro, então o jogo espera de 6 a 20 milissegundos a cada 5 segundos, em vez de 100 a 350.
- Zerar memória ficou mais rápido: o jogo zera estruturas e tabelas (entre elas a da colisão dos carros) em mais de 650 lugares. Isso era feito uma palavra por vez; agora é uma zeragem direta.
- Menos passos de física quando o jogo fica lento: o maior passo da física agora é 1/20 de segundo em vez de 1/30. Perto dos adversários o jogo roda mais ou menos um passo de física a menos por quadro (quase 3 ms a menos) e ganha cerca de 1 fps em todo lugar, sem tremer.

As mudanças do mixer, da trava do som e da zeragem de memória foram conferidas contra o código original (o som bloco a bloco e cada zeragem palavra por palavra), sem nenhuma diferença.

## Situação

- Abre os menus, a carreira, o modo livre e as corridas. Música, som dos motores, HUD, minimapa, desfoque de velocidade e a luz dos faróis no chão funcionam.
- A imagem é desenhada em 1280x720, widescreen (o original era 720x480). O brilho das luzes e o desfoque ficam no tamanho original.
- A corrida segue o tempo real: quando um quadro demora mais, o jogo avança o tempo que passou, e o cronômetro, o trânsito e os adversários não ficam em câmera lenta.
- A física dos carros roda em passos curtos, de no máximo 1/20 de segundo, mesmo quando o quadro é mais longo. Assim os carros não tremem parados e a direção responde como deve.
- O som 5.1 do jogo é reduzido para estéreo sem estourar: a música não pende para um lado e um limitador segura os picos quando muitos sons tocam juntos.
- O motor acompanha o giro do carro: o jogo coloca o giro de cada carro na submixagem por onde tocam os sons do motor, e essa submixagem agora posiciona o som. Assim o trânsito, as buzinas e as batidas também vêm de onde estão e ficam mais baixos com a distância.
- A música acompanha mesmo com fps baixo, a música do menu não toca mais por cima da corrida e os sons saem com menos atraso.
- O mixer de som lê cada voz mono uma vez só por amostra, o que o deixou uns 28% mais leve no console. Isso ajuda principalmente nas ruas movimentadas, onde tocam 20 sons ou mais ao mesmo tempo.
- Os carros da garagem voltaram a ficar no chão. Antes eles afundavam e tremiam: a garagem rodava os passos extras de física só no mundo, sem a atualização do próprio carro, e a gravidade vencia a suspensão. Agora cada passo extra roda os dois, e os 60 passos que o jogo usa para assentar um carro na vitrine usam o 1/60 de segundo original.
- O decodificador de música (WMA) ficou mais leve: as partes mais pesadas agora rodam em código nativo, com o mesmo resultado do original. No console cada bloco de música custa mais ou menos a metade, então os menus, a garagem e a troca de música engasgam bem menos.
- As corridas ficaram mais lisas: as outras threads do jogo não ficam mais esperando o mixer de som para rodar, o que segurava a thread principal sempre que muitos carros estavam perto, como na largada. No meu console isso deu uns 20% a mais de fps nas corridas.
- Acabou a travada logo antes da linha de chegada. Era a troca de música: o decodificador continuava decodificando pacotes que iam para o lixo logo em seguida.
- As ruas com muitos carros ficaram mais leves: a gravação dos comandos de desenho ficou mais barata, e a geometria que se repete é desenhada direto de buffers da GPU. Esses buffers respeitam a memória livre do console: param de crescer quando ela fica curta e são soltos se ela ficar crítica.
- As três rotinas mais pesadas da física dos carros (colisão de caixa contra triângulo, de segmento contra triângulo e a composição de transformações) rodam em código nativo, com o mesmo resultado do original, conferido chamada a chamada.
- Uma buzina do trânsito podia ficar tocando sem parar até os menus. Agora o som que o jogo larga num canal liberado fica mudo, como no console original.
- Apagar um perfil e criar outro com o mesmo nome voltou a funcionar.
- O desfoque de velocidade ficou mais suave por padrão (0.3 no `desfoque.txt`; 1 é o original, 0 desliga).
- O desempenho no console está na tabela abaixo.
- Os vídeos de abertura (Rockstar, Rockstar San Diego e a abertura do jogo) tocam, assim como os vídeos tutoriais.
- Salvar e carregar perfis funciona no console. Ainda não testei a carreira inteira nem os replays.

## Desempenho

Medido no meu console RGH, em 720p, com o `trafego.txt` e o `lod.txt` padrão. O fps depende principalmente de quanto da cidade aparece na tela, então muda bastante ao longo da mesma pista. Mesmo com fps baixo, a corrida anda no tempo real.

| Onde | FPS |
|---|---|
| Menus e telas de abertura | 25 a 30 |
| Ruas leves (áreas abertas, pouca coisa em volta) | 19 a 23 |
| Ruas médias | 15 a 16 |
| Ruas pesadas (centro, muitos prédios e trânsito) | 11 a 13 |

O jogo foi feito para 30 fps no Xbox original. Aqui o limite é o processador: o código x86 traduzido roda mais devagar no PowerPC do 360 do que o original rodava no processador dele. A física em passos curtos custa alguns milissegundos por quadro, mas é o que mantém os carros estáveis e o controle certo com o tempo real.

## Do que você precisa

- Um Xbox 360 com RGH ou JTAG.
- Sua própria cópia do jogo, versão americana, extraída do disco: `default.xbe` e todos os arquivos e pastas ao lado dele. O SHA-1 do XBE tem de ser `5bca1cf092edaadf876e8f80129900407a4a07b8`.
- Windows 64 bits. Eu compilo no Windows 11.
- **Visual Studio 2010**. O SDK precisa dele. Eu uso a edição Ultimate.
- **Xbox 360 SDK 2.0.21256** (XDK), instalado depois do VS 2010. O instalador define a variável `XEDK`. Confira com `echo %XEDK%`.
- **Visual Studio 2022 Build Tools**, com a carga "Desenvolvimento para desktop com C++". Traz MSVC, CMake e Ninja, usados nas ferramentas do PC.
- **Git**. O CMake usa para baixar o Zydis e o toml++.
- **Python 3**. Sem pacotes extras.

## Criando o seu próprio XEX, passo a passo

1. Instale tudo da lista acima, nessa ordem (VS 2010, depois o XDK, depois o VS 2022 Build Tools, o Git e o Python). Abra um prompt de comando novo e confira se `echo %XEDK%` mostra a pasta do SDK.

2. Baixe este projeto: `git clone https://github.com/EduDicaseGameplay/MidnightClub3-DUB-Remix-X360.git`, ou baixe o ZIP pelo botão verde **Code** e extraia. Use um caminho curto e sem caracteres especiais, como `C:\mc3`.

3. Copie o seu `default.xbe` para `pc-recomp\assets\default.xbe`.

4. Compile as ferramentas do PC (o analisador de XBE e o recompilador). Rode `tools_build.bat`, ou abra o **x64 Native Tools Command Prompt for VS 2022** na pasta do projeto e rode:

   ```
   cmake -S x360/tools -B x360/tools/build -G Ninja -DCMAKE_BUILD_TYPE=Release
   cmake --build x360/tools/build
   ```

5. Compile o runtime (kernel, Direct3D, áudio e as correções do jogo) para o 360:

   ```
   powershell -ExecutionPolicy Bypass -File x360\build_runtime.ps1
   ```

6. Traduza o jogo, compile e gere o XEX:

   ```
   python build_all.py
   ```

   Isso cria `pc-recomp\generated` a partir do seu XBE, compila em `x360\build\gen` e gera `x360\build\default.xex`. Se o compilador do VS 2010 der erro interno em alguma função, ou o linker falhar num arquivo na otimização do link, o script separa e tenta de novo. No meu PC a compilação inteira leva uns 15 minutos, quase tudo no link.

   Para gerar de novo depois de mudar só o runtime, rode `x360\build_runtime.ps1` e depois `x360\build_xex.ps1`. Se mudar o `x360\runtime\cpu\x86_ops.h`, rode também `x360\build_gen.ps1` antes do `build_xex.ps1`, porque esse arquivo entra em todo o código traduzido.

7. O seu XEX fica em `x360\build\default.xex`. Instale como explicado abaixo.

## Instalando no console

1. Crie uma pasta no HD ou num pendrive e copie para ela todos os arquivos e pastas do disco do jogo, incluindo o `default.xbe`.
2. Coloque o `default.xex` na mesma pasta. O XBE tem de ficar lá, porque o port lê os dados dele.
3. Abra o `default.xex` pelo Aurora, FreeStyle Dash ou XeXMenu.
4. Os saves ficam em `hdd`, dentro da pasta do jogo. O log é salvo como `mc3_360.log` na mesma pasta.

### Cinco arquivos com nome longo demais para o HD

O HD e os pendrives do 360 aceitam nomes de arquivo de até 42 caracteres. Cinco telas de carregamento da pasta `flash` do jogo têm nomes maiores, então a cópia pode falhar ou pular esses arquivos. Renomeie os cinco uma vez, à mão, na pasta `flash` da sua cópia (o mais fácil é no PC, antes de copiar). O port os encontra pelo nome curto:

| Nome original (em `flash`) | Renomeie para |
|---|---|
| `loadscreen_career_tournament_AtlDubOne.xbck` | `loadscreen_ca_tournament_AtlDubOne.xbck` |
| `loadscreen_career_tournament_AtlDubTwo.xbck` | `loadscreen_ca_tournament_AtlDubTwo.xbck` |
| `loadscreen_career_tournament_DetMuscle.xbck` | `loadscreen_ca_tournament_DetMuscle.xbck` |
| `loadscreen_career_tournament_SDCompound.xbck` | `loadscreen_ca_tournament_SDCompound.xbck` |
| `loadscreen_career_tokyo_TKSportsBikeClub.xbck` | `loadscreen_ca_tokyo_TKSportsBikeClub.xbck` |

Sem eles o jogo funciona normalmente: só essas telas de carregamento não aparecem.

Back + Start por 2 segundos volta para o dashboard.

## Arquivos de opção

Arquivos na pasta do jogo, ao lado do `default.xex`:

| Arquivo | Efeito |
|---|---|
| `trafego.txt` | Dois números de 0.2 a 1.0: densidade de trânsito e de pedestres. `1.0 1.0` é o jogo original, `0.7 0.7` é o padrão, números menores deixam as ruas mais vazias |
| `lod.txt` | Um número de 0.4 a 1.0: a que distância os modelos trocam para a versão detalhada e os objetos da cidade são desenhados. `1.0` é o original, `0.75` é o padrão |
| `desfoque.txt` | Um número de 0 a 1: a força do desfoque de velocidade. `1` é o jogo original, `0.3` é o padrão, `0` desliga |
| `passo.txt` | Um número de 0.034 a 0.134: quanto tempo, em segundos, um quadro pode avançar a corrida. `0.1` é o padrão. Menor deixa o carro mais fácil de controlar com fps baixo, mas a corrida fica um pouco mais lenta que o tempo real |
| `subpasso.txt` | Um número de 0.033 a 0.067: o maior passo da física, em segundos. `0.05` (1/20) é o padrão, `0.0333` (1/30) é o do Xbox original. Maior dá um pouco mais de fps, mas com `0.067` os carros tremem parados |
| `aspect43.txt` | Arquivo vazio: avisa o jogo que a TV é 4:3 |
| `sem_widescreen.txt` | Arquivo vazio: 720p em 4:3 |
| `sem_720p.txt` | Arquivo vazio: desenha na resolução original, 720x480. Quase não muda o fps, porque o limite é o processador |
| `semintro.txt` | Arquivo vazio: pula os vídeos de abertura |
| `nogamma.txt` | Arquivo vazio: mantém o gamma de saída da TV como está |
| `debug_buttons.txt` | Arquivo vazio: L3 salva uma captura de depuração, Back muda o gamma |

## Créditos

O runtime vem dos meus ports de [Jet Set Radio Future](https://github.com/EduDicaseGameplay/JetSetRadioFuture-X360) e [Bloody Roar Extreme](https://github.com/EduDicaseGameplay/BloodyRoarExtreme-X360) para Xbox 360, que usam a ferramenta [XboxXBE-Recomp](https://github.com/TGP482/XboxXBE-Recomp) e o [BloodyRoarExtremeRecomp](https://github.com/bromurok/BloodyRoarExtremeRecomp). Várias correções seguem o port para Windows [MidnightClub3-Port](https://github.com/christiand0797/MidnightClub3-Port): o relógio de passo fixo, os replays, os eventos da carreira, a cópia de profundidade dos faróis, o nível de detalhe e a densidade de trânsito. A correção da música WMA, a submixagem dos sons do motor e do mundo e a forma como um fluxo de música parado devolve os dados seguem o mc3port. Detalhes e licenças em `THIRD_PARTY.txt` e `pc-recomp`.

Midnight Club 3: DUB Edition Remix pertence à Rockstar Games e à Take-Two Interactive. Este é um projeto de fã, sem ligação com elas.
