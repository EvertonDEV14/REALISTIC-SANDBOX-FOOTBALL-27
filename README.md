# REALISTIC SANDBOX FOOTBALL 27

Simulador de futebol em estilo *sandbox*, feito em **C++20** com **raylib**,
**CMake** e dados em **JSON**. O universo inicial traz o **Brasileirão Série A
2026**, a **Premier League 2026/27** e **La Liga 2026/27**, com 60 clubes e cerca
de 1.700 jogadores reais. Todas as avaliações são estimativas próprias do jogo.

> Status: **Etapa 3 concluída** (versão 0.3.2), sobre as Etapas 2 e 2.5. O que
> ficou parcial ou para depois está em
> [`docs/RELATORIO-ETAPA3.md`](docs/RELATORIO-ETAPA3.md).

O que há no jogo:

- **Partida Rápida**: partida 3D com física da bola, regras, árbitro, IA,
  estádios, torcida, apresentação, tática na pausa e resumo.
- **Modo Carreira** (técnico de clube): calendário, liga e copas, partidas em
  3D ou simuladas, temporadas seguidas, mercado, coletivas, treinos,
  patrocínios fictícios e central de notícias.
- **Modo Torneio**: as competições do jogo ou um torneio criado por você (nome,
  cores, troféu 3D, formato, regras, participantes e estádio da final), rodada
  a rodada até a tela do campeão.
- **Criador de Cenários**: universos alternativos para a carreira (ligas com
  divisões, acesso e rebaixamento, clubes transferidos, copiados ou criados e
  competições próprias), sem alterar as ligas do jogo.
- **Finais de campeonato**: entrada em campo com a taça no centro do gramado e
  premiação num palco com o nome da competição.
- **Jogadores**: rosto e corpo próprios para cada um, mãos com dedos, andar e
  correr a partir de pessoas capturadas, contato, fôlego e quedas físicas.
- **Cenas e replays**: gol, cartões, confrontos, pênaltis, faltas, escanteios.
- **Editores**: clubes, uniformes, estádios, jogadores, rostos, cabelo, bolas,
  chuteiras, placas de publicidade, cenários e sons; o que é editado vale nas
  partidas.

Relatórios das etapas anteriores: [`Etapa 2`](docs/RELATORIO-ETAPA2.md) e
[`Etapa 2.5`](docs/RELATORIO-ETAPA2.5.md).

## Baixar e jogar (Windows)

1. Baixe [`download/RSF27-Windows-x64.zip`](download/RSF27-Windows-x64.zip)
   (no GitHub, abra o arquivo e clique em **Download raw file**).
2. Extraia o ZIP inteiro em uma pasta.
3. Abra **`REALISTIC SANDBOX FOOTBALL 27.exe`**. Se o SmartScreen avisar que o
   aplicativo não é reconhecido, clique em *Mais informações* → *Executar assim
   mesmo* (o executável não tem assinatura digital).
4. No menu principal, escolha **Partida Rápida** → liga → clubes → uniformes →
   escalação → pré-jogo → **Iniciar partida**.

Requisitos: Windows 10/11 64 bits e vídeo com OpenGL 3.3. Instruções completas
no arquivo `LEIA-ME.txt` dentro do pacote.

## Controles

Menus:

| Ação | Teclado | Controle |
| --- | --- | --- |
| Navegar | Setas | Direcional / analógico |
| Confirmar | Enter | A |
| Voltar | Esc | B |
| Trocar aba / liga | Q / E | LB / RB |
| Ações da tela | R / F | X / Y |
| Ação principal | Tab | Start |
| Tela cheia | F11 ou Alt+Enter | — |
| Captura de tela | F12 | — |

O mouse funciona em todas as telas (clique, roda para rolar). A barra inferior
de cada tela mostra os atalhos disponíveis.

Partida (teclado e mouse; todos os comandos podem ser trocados em
**Configurações → Controles**):

| Ação | Padrão |
| --- | --- |
| Mover | W A S D |
| Correr | Shift esquerdo (segure) |
| Chutar (mira no cursor, segure para dar força) | Botão esquerdo |
| Passe (para o companheiro mais próximo do cursor) | Botão direito |
| Passe em profundidade / passe alto e cruzamento | Q / F |
| Chute colocado / rasteiro / cavadinha (segure ao soltar o chute) | Ctrl / C / R |
| Proteger a bola | Espaço |
| Trocar de jogador | E |
| Desarme / carrinho | Espaço / X |
| Pressionar / conter (sem a bola) | Botão esquerdo / botão direito |
| Pressão do companheiro / saída do goleiro | C / Q |
| Pausar | Esc ou P |
| Radar / câmera aberta ou próxima | Tab / V |
| Pular a cena ou o replay na tela, ou a preparação de uma bola parada | Enter |
| Estilo do pênalti só nesta cobrança (o de cada jogador fica no editor) | T |
| Diagnóstico de desempenho | F3 |

Nas cobranças do seu time (saída de bola, lateral, escanteio, tiro de meta,
falta e pênalti) você controla o cobrador e a partida espera a cobrança; a
tela mostra quais teclas usar.

Nas cobranças do adversário, seu jogador respeita as distâncias da regra como
todos os outros (9,15 m na falta e no escanteio, 2 m no lateral, fora da área
no tiro de meta e no pênalti, no próprio campo na saída de bola): se estiver
perto da bola, ele se afasta sozinho, e a cobrança espera (alguns segundos,
no máximo) até que todos respeitem a distância. Ninguém pode disputar a bola
com o goleiro que a segura nas mãos. As restrições acabam assim que a bola
entra em jogo.

No escanteio a câmera mostra o cobrador, a bola e a área enquanto a cobrança
é preparada e acompanha o cruzamento. No pênalti ela fica atrás do cobrador
quando ele chega à bola, acompanha a bola depois do chute até o lance
terminar (gol, defesa ou bola fora, inclusive além da linha de fundo) e
volta à câmera de jogo com um movimento suave, sem cortes.

Com as cenas cinematográficas completas (o padrão, em **Configurações →
Partida**), a falta ao alcance do gol é apresentada antes da cobrança: o
jogador derrubado e o árbitro logo depois da falta, o cobrador indo à bola e
ajeitando-a no local, e a barreira com o goleiro vistos de trás da bola. Faltas
longe do gol às vezes ganham uma cena curta, com o derrubado e o cobrador.
Depois de um cartão, a cena não repete o derrubado. **Enter** pula a cena e
deixa o cobrador na marca. A maioria dos escanteios também ganha uma cena: o
cobrador indo até a bandeirinha e a bola no arco quando ele chega a ela, sem
atrasar a cobrança. Nas cenas da falta e do escanteio nenhum plano passa como
um relâmpago: cada um fica pelo menos 1 segundo na tela.

Na falta direta perto da área, a câmera fica atrás da bola com o cobrador, a
barreira e o gol na tela; o cursor mira no gol e as teclas de movimento
escolhem **onde o pé toca a bola** (o quadrado pequeno dentro do quadrado em
volta da bola): no lado direito da bola ela curva para a esquerda, no
esquerdo para a direita; embaixo ela sobe mais, em cima cai mais rápido; no
centro vai mais reta e mais forte; com a parte de fora do pé (trivela) ou na
borda da bola o chute erra mais. O cobrador bate com o **pé preferido**
(destros vêm pela esquerda, canhotos pela direita) e uma linha contínua
mostra a trajetória que o chute faria. Segure o botão de chute para a força:
o cobrador corre para a bola e bate.

No pênalti a seu favor, o cobrador espera no início da corrida do **estilo
dele** e um **círculo em volta da bola** cresce e diminui: o tamanho dele na
hora em que você solta o chute decide a precisão (pequeno e verde: certeiro;
amarelo e laranja: menos; grande e vermelho: o chute pode sair). Mire no gol
com o mouse ou com as teclas de movimento (W A S D); com o chute trocado
para uma tecla em **Configurações → Controles**, a cobrança inteira dispensa
o mouse. Uma faixa discreta embaixo da tela mostra o estilo, o que está
acontecendo e as teclas. Em **Opções de visualização**, "Mira do pênalti"
mostra ou esconde a marca da mira no gol (escondida, a mira continua
respondendo ao mouse e às teclas: a cobrança fica mais difícil).

Cada jogador tem o seu estilo de pênalti, escolhido no editor de jogadores
(aba Dados, "Pênalti") e salvo com ele. Quem não tem um escolhido recebe um
estilo gerado pelo jogo a partir do jogador, sempre o mesmo (os mais frios
tendem à paradinha e à pausa, os de chute forte à corrida longa); o editor
mostra "(gerado)" ao lado. Não são dados oficiais. **T** troca o estilo só
daquela cobrança:

- **Tradicional**: corrida de alguns passos, o chute mais firme.
- **Paradinha**: ele quase para perto da bola olhando o goleiro; se o goleiro
  cair antes, mova a mira para o outro canto. Um pouco menos precisa, e um
  goleiro paciente lê melhor a cobrança.
- **Corrida curta**: um ou dois passos e o chute; o goleiro tem menos tempo
  para ler. Um pouco menos precisa.
- **Pausa antes do chute**: segura o último passo por um instante e bate:
  quebra o tempo do goleiro, que às vezes cai antes (menos que na paradinha).
  A mira não muda mais depois do chute ordenado.
- **Corrida longa**: sai de longe e chega rápido; a bola sai mais forte e um
  pouco menos colocada.
- **Característico: passos curtos**: trote de passos curtos e rápidos até a
  bola; o goleiro acerta menos o momento do chute.

No pênalti contra, escolha o salto do goleiro com as teclas de movimento; na
paradinha e na pausa, segurar um lado quando o cobrador para faz o goleiro
cair antes.

### Tática e substituições

Na pausa (**Esc** → **Tática e substituições**) e no intervalo (botão
**Táticas**) abre-se o campo do seu time:

- **Arraste qualquer jogador para qualquer lugar do campo** (formação
  livre). Enquanto ele é arrastado, o campo mostra as zonas e a posição de
  cada uma — perto da área adversária, atacante; pelos lados no ataque,
  ponta; no meio, meio-campista (volante mais atrás, meia mais à frente);
  no centro da defesa, zagueiro; pelos lados na defesa, lateral (ala um
  pouco mais à frente); no próprio gol, goleiro —, com a zona embaixo dele
  acesa, a posição que ele vai ganhar e a formação que vai ficar
  ("4-3-3 » 5-2-3"). Ao soltar, a posição é identificada ("Posição
  identificada: ZAG (Zagueiro)") e a formação passa a ter o nome das suas
  linhas: um meio-campista levado à zaga faz do 4-3-3 um 5-2-3, e na
  partida ele joga na linha dos zagueiros, com a função natural da nova
  posição. O lugar final é sempre válido: dentro do campo, longe dos
  companheiros (sem dois jogadores no mesmo ponto). Solto no próprio gol,
  ele vai para o gol e o goleiro assume o lugar dele (com o uniforme
  trocado); o goleiro solto sobre um companheiro troca de lugar com ele — o
  time nunca fica sem goleiro. O topo do campo mostra a formação, as linhas
  (defesa, volantes, meio-campo, meias, ataque) e um aviso quando a
  formação deixa o time exposto (ninguém na defesa, um só defensor,
  ninguém no ataque). **Restaurar** volta à formação original e as setas de
  **Formação** trocam o esquema; cada jogador vai para o lugar em que rende
  mais.
- **Clique em um jogador** para escolher a **função** da posição dele. Cada
  posição tem as suas; no meio-campo central, por exemplo: **volante**
  (fica à frente da defesa e quase não chuta), **meio-campista central**
  (equilibrado) e **meia ofensivo** (joga atrás dos atacantes, infiltra e
  chuta mais). A função muda onde ele se posiciona com e sem a bola, se
  ataca o espaço e o que prefere fazer com ela (passe, passe em
  profundidade, cruzamento, drible ou chute). "Trocar de posição" troca dois
  jogadores de lugar.
- **Substituições**: escolha o reserva no banco. Durante o jogo a troca é
  feita na próxima parada: o jogador que sai caminha até o ponto mais
  próximo da linha (ele deixa de jogar no mesmo instante e não volta) e o
  reserva entra pelo meio-campo, do lado dos bancos; a partida espera a
  troca terminar e cada troca soma 30 segundos aos acréscimos. Valem as
  regras usuais: **5 substituições em até 3 paradas** (as feitas no
  intervalo não contam parada) e quem saiu não volta. No intervalo a troca é
  feita na hora. O computador também substitui, a partir dos 58 minutos, os
  jogadores mais cansados ou pendurados com cartão.

A mesma formação livre existe na **escalação** antes da partida (Partida
Rápida → Escalações): arraste os titulares no campo, com as mesmas zonas,
posições identificadas e nome da formação; as notas de ataque, meio e
defesa já contam cada um na posição nova, **Escalação automática** escolhe
os melhores para os lugares como estão e **Restaurar** volta à formação. A
partida começa com essa formação (também no quadro de escalação da
abertura).

Ao fim de cada tempo, com os acréscimos esgotados, o árbitro só apita quando
a jogada termina: um ataque perigoso segue até acabar; escanteio, pênalti e
faltas ou laterais no ataque são cobrados e concluídos; com a bola no
meio-campo o apito é imediato.

O relógio da partida segue uma regra só, decidida em um único lugar do motor
(`Match::clockMode`). Com a bola em jogo, e também em laterais e tiros de
meta, ele corre na velocidade configurada: a "Duração de cada tempo" vale 45
minutos de jogo, então com 5 minutos são 9 segundos de jogo por segundo real.
As paradas mostradas por inteiro correm a **1 segundo de jogo por segundo
real**, sem acelerar:

- a comemoração do gol;
- o cartão mostrado pelo árbitro e a chance decisiva perdida;
- a preparação e a cobrança de pênalti, falta e escanteio, até a bola
  cobrada ser jogada por outro jogador ou sair (no máximo 4 segundos depois
  do chute);
- qualquer cena da apresentação que estiver na tela.

No replay o relógio fica congelado. Antes da saída de bola e no intervalo ele
fica parado. Quando a parada termina, ele volta sozinho à velocidade
configurada. Pular uma cena (Enter) não muda a regra: a falta continua a 1
segundo por segundo até ser cobrada. Esgotados os acréscimos, o relógio corre
em segundos reais enquanto o árbitro espera a jogada terminar. Como as paradas
não são aceleradas, cada tempo leva um pouco mais de tempo real do que a
duração escolhida.

Durante os replays (do gol e da falta) o placar sai da tela junto com o resto
do HUD da partida: ficam só a etiqueta REPLAY (o ângulo, a câmera lenta e o
andamento), a transição com o logo da competição e a tecla de pular. O placar
some e volta enquanto a transição cobre a tela. O painel do gol, o cartão de
substituição e os avisos do árbitro que estavam na tela esperam o replay
acabar e continuam de onde pararam.

Em **Configurações → Partida**, "Rede do gol" escolhe a rede **firme** (cede
menos e volta rápido) ou **solta** (a bola entra mais fundo e a rede balança
mais). Em **Configurações → Gráficos**, a textura do gramado acompanha o nível
de qualidade.

O controle (gamepad) navega pelos menus, mas não é necessário: a partida é
jogada com teclado e mouse.

## Corpo, contato e fôlego

- **Cada pessoa é uma.** Rosto, altura, porte, cabelo e jeito de correr são
  próprios e sempre os mesmos. São gerados a partir dos dados do jogo, não são
  retratos.
- **Contato.** Um esbarrão tira o equilíbrio: o jogador balança, abre os braços
  e perde passada. Só cai quem não consegue mais se segurar, e nem toda falta
  derruba. Lado a lado na corrida, o mais forte desloca o outro.
- **Quedas.** Quem cai segue a física do contato e se levanta de onde parou.
- **Fôlego.** O pique cansa em segundos; andar ou parar devolve quase tudo, mas
  o desgaste da partida fica. Quem está ofegante corre menos, perde mais
  divididas e, na bola parada, apoia as mãos nos joelhos.
- **Confronto.** Antes de alguns vermelhos diretos, um companheiro de quem
  sofreu a falta vai tirar satisfação, e o árbitro separa os dois. É raro
  (cerca de uma partida em 23) e pode ser pulado.

## Finais de campeonato

A final de uma copa ou de um torneio (na Carreira, no Modo Torneio ou num
cenário) tem apresentação própria. Nada disso aparece em amistosos ou nas
outras partidas, que continuam com a entrada de sempre.

**Entrada em campo.** O troféu da competição espera no centro do gramado,
sobre um pedestal com o nome dela. Os árbitros saem do túnel à frente e
esperam junto à taça; os dois times vêm em duas filas, cada um do seu lado,
com o capitão à frente, passam pela taça sem encostar nela e se alinham dos
dois lados. No caminho, a **cena da taça** dura 5 segundos: a câmera dá a
volta no troféu, em foco, com os dois times entrando ao fundo, e volta à
transmissão sem corte brusco. As duas torcidas recebem os times com
sinalizadores, fumaça e papel picado nas cores dos clubes.

**Premiação.** Se a partida decide o título, o apito final abre a cerimônia, em
12 momentos: o apito, a alegria dos campeões, a tristeza dos vencidos, a festa
da torcida, o palco, as medalhas uma a uma (o capitão por último), o capitão
com a taça (ele a tira do pedestal, beija, mostra aos dois lados e devolve), a
espera com o elenco agachado em volta dele, o **levantamento** com jatos de
faíscas e confete nas cores do campeão, o estádio visto de cima com fogos, a
volta até a torcida e a foto do time. Depois vem a tela do campeão.

O palco tem degraus, um arco iluminado, torres de luz e, sempre a partir dos
dados da competição, nunca de um texto fixo:

| No palco | De onde vem |
| --- | --- |
| **CAMPEÕES**, no alto do arco | sempre |
| nome do campeonato, na faixa do arco | a competição da partida, também as criadas por você |
| **FINAL** (ou a temporada, numa liga) | a fase da partida |
| cores do palco, da faixa e do pedestal | as cores da competição |
| troféu | um dos três modelos 3D, o escolhido para a competição |
| confete, fumaça e bandeiras | o uniforme do clube campeão |

Quem levanta a taça é o capitão em campo; sem ele, o vice-capitão e, na falta
dos dois, o melhor jogador do time. Uma liga também tem a cerimônia quando a
partida da última rodada decide o título; aí a entrada em campo é a comum,
porque não é uma final.

| Tecla | Na entrada | Na cerimônia |
| --- | --- | --- |
| Espaço ou clique | pula a apresentação | passa ao momento seguinte |
| Enter ou Esc | pula a apresentação | vai direto à tela do campeão |

A duração da entrada segue **Configurações → Partida → Apresentação da
partida**; com as **Cenas estendidas** ligadas (padrão), numa final ela é
sempre a completa.

## Personalização

Em **Personalização** (menu principal):

- **Clubes**: criar e editar nome, sigla, escudo (desenhado ou importado),
  cores, uniformes (cores, padrões, textura importada), estádio, torcida
  (bandeiras, densidade e faixas com texto, imagem ou os dois; a imagem nunca
  é esticada e, com texto, fica à esquerda dele), sons (hino, canto da
  torcida, som de gol) e o
  **elenco** (criar, editar, remover jogadores criados e completar o elenco
  com jogadores genéricos fictícios identificados como tal).
- **Jogadores**: dados (nome, nacionalidade, nascimento, altura, número,
  posições, pé preferido e estilo de pênalti), 28 atributos com geral calculado por posição, rosto desenhado pelo
  jogo, foto importada (tamanho, posição, proporção e opacidade) ou
  rosto feito por IA, cabelo e barba com camadas pintadas, corpo e chuteiras.
  Cada jogador tem uma miniface 3D gerada da própria aparência.
- **Estádios**: a partir de modelos-base (lugares, tamanho, distância do campo,
  cobertura, cantos, refletores, corte da grama) ou de um modelo 3D importado
  (GLB, GLTF ou OBJ).
- **Bolas** (cores, textura, modelo 3D importado) e **chuteiras** (cor, modelo
  3D importado).
- **Placas de publicidade**: listas de anúncios para as placas de LED em volta
  do campo, por **competição** (ou amistosos), **clube** (nos jogos em casa) e
  **estádio**, mais uma **lista padrão**. São 8 posições que trocam a cada 7
  segundos; as listas da partida se alternam e a padrão completa as posições
  livres (sem lista própria, o jogo usa a dele: nomes dos clubes, estádio,
  competição, FAIR PLAY, RESPEITO). Uma lista marcada como **exclusiva**
  substitui as outras. Cada anúncio tem texto, imagem ou os dois, com cores
  próprias ou as do mandante/visitante. A imagem **nunca é esticada**: cabe
  inteira (faixas na cor de fundo) ou preenche a placa cortando as bordas; com
  texto, vira um logotipo à esquerda. Os textos aceitam `{casa}`, `{visitante}`,
  `{estadio}` e `{competicao}`. Ficam em
  `saves/universes/<universo>/ads.json`; saves antigos, sem esse arquivo,
  continuam funcionando com a lista do jogo.
- **Sons** e **biblioteca de mídia** (imagens, áudios e modelos importados).

Imagens importadas podem ser **PNG, JPG, BMP, TGA, GIF** (o primeiro quadro),
**QOI** ou **PSD** (salvo com "maximizar compatibilidade"). As que não são PNG
ou JPG são convertidas para PNG na importação. WebP, AVIF e SVG não são lidos:
converta-os para PNG antes.

Tudo é gravado na pasta `saves` e usado automaticamente na próxima partida.
Rostos por IA só funcionam com um provedor configurado pelo usuário — o jogo
não inclui modelo de IA. Veja [`docs/FACE_AI.md`](docs/FACE_AI.md).

## Criador de Cenários

Em **Cenários** (menu principal) o jogador monta universos alternativos para a
carreira:

- **Começo**: uma cópia do universo do jogo (as três ligas, os 60 clubes e as
  copas) ou um cenário em branco. Os cenários salvos podem ser abertos,
  duplicados e apagados.
- **Ligas**: criar uma liga ou importar uma do jogo; nome, nome curto, país,
  cores, troféu (três modelos 3D), calendário (o de uma liga do jogo), turno
  único ou turno e returno, pontos por vitória, critérios de desempate em
  ordem, **divisão abaixo** e quantos clubes **descem e sobem** entre as duas.
  As ligas do cenário são de pontos corridos.
- **Clubes**: transferir um clube entre as ligas do cenário (ele sai da liga
  antiga), trazer um clube do jogo ou criado por você, **substituir** um clube
  por outro, **copiar** um clube (vira um clube novo, com elenco e ids
  próprios, sem conflito com o original) ou **criar** um clube no editor.
- **Competições**: copiar uma copa do jogo ou criar uma nova; nome, cores,
  troféu, estádio da final, formato (pontos corridos, mata-mata ou grupos +
  mata-mata) com as mesmas regras do Modo Torneio, e participantes: quantos
  clubes de cada liga (os melhores da tabela da temporada anterior; na
  primeira, os elencos mais fortes) e clubes convidados.
- **Pendências**: o editor lista o que impede uma carreira (liga com menos de
  2 clubes, elenco com menos de 11 jogadores, divisões em ciclo, mais da
  metade da liga rebaixada, competição com menos de 2 participantes ou com um
  formato que não fecha com o número de clubes, entre outras).

Os cenários ficam em `saves/scenarios/<id>.json` e **não alteram** as ligas e
as competições originais. Em **Modo Carreira → Nova carreira**, o passo 1
escolhe o universo (o do jogo ou um cenário sem pendências) e a liga. A
carreira guarda uma cópia do cenário: os acessos e rebaixamentos de cada
temporada mudam só essa carreira, e o cenário salvo continua igual. Os saves de
carreira anteriores (versão 2) continuam abrindo no universo do jogo.

Limitações atuais: as ligas do cenário não têm fase final (só pontos
corridos); o acesso e o rebaixamento trocam o mesmo número de clubes entre duas
divisões; a carreira em um cenário disputa a liga do clube e as competições que
recebem clubes da pirâmide dele (as copas de outros países são ignoradas no
calendário do clube); carreiras de seleções nacionais não existem.

## Desempenho

- **Configurações → Gráficos**: qualidade Mínima, Baixa, Média, Alta, Ultra ou
  Automática (recomendação pela placa de vídeo, refinada pelo tempo de quadro
  medido nas partidas). **Configurações → Vídeo**: escala de renderização 3D e
  limite de FPS.
- Torcida desenhada com **instâncias** na GPU, em **três níveis de detalhe**
  escolhidos por bloco de assentos pela altura dos torcedores na tela (perto:
  rosto, mãos, cabelo e cachecol; médio: membros arredondados; longe: caixas).
  Blocos fora da vista da câmera não são desenhados; nas qualidades Mínima e
  Baixa só o nível mais simples. Cada torcedor tem físico, altura, tom de pele,
  cabelo e roupas próprios, senta-se no assento e reage ao jogo (levanta,
  aplaude, ergue os punhos, comemora o gol, lamenta e acompanha a bola).
- Jogadores com **três níveis de detalhe** escolhidos pela altura na tela (o
  limite depende da qualidade); cada jogador desenha só o próprio cabelo,
  barba e adereço, e as sombras usam a versão leve.
- **F3** durante a partida mostra FPS, tempo de quadro, lógica e cena,
  triângulos, níveis de detalhe, torcida, sombras e resolução da cena.

## Compilar

Requisitos: CMake 3.21+, compilador C++20 (GCC 11+, Clang 14+ ou MSVC 2022) e
Ninja (opcional). A raylib 5.5 é baixada automaticamente pelo CMake; para usar
uma cópia local, passe `-DRSF_RAYLIB_SOURCE_DIR=/caminho/raylib`.

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
```

```bash
cmake --build build
```

```bash
./build/rsf_tests --root .
```

O executável fica em `build/` junto com cópias de `assets/`, `data/` e
`config/`. No Linux são necessários os pacotes de desenvolvimento do X11 e do
OpenGL (por exemplo `libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev
libxi-dev libgl1-mesa-dev`).

### Windows

- **Visual Studio 2022**: abra a pasta do projeto (suporte a CMake) e compile o
  alvo `rsf27`, ou use `cmake -S . -B build -G "Visual Studio 17 2022"`.
- **MinGW-w64 a partir do Linux** (gera o ZIP portátil em `download/`):

```bash
tools/package_windows.sh
```

## Estrutura do projeto

```
src/
  app/            janela, pilha de telas, transições, diálogos, avisos, tour de capturas
  graphics/       fontes, texto, ícones, fundo, escudos, uniformes, bandeiras
  ui/             entrada (teclado/mouse/controle), foco, widgets, visões do jogo
  audio/          efeitos e áudio de estádio sintetizados, mixer, prévia de áudio
  menus/          carregamento, menu principal, configurações
  quickmatch/     Partida Rápida (liga, clubes, uniformes, escalação, pré-jogo)
  match/ ai/      motor da partida (bola, jogadores, regras, árbitro) e IA
  controls/       comandos da partida e mapeamento editável
  matchday/       tela da partida, HUD, apresentação, entrada das finais,
                  cerimônia do título, cenas, câmera, resumo
  render/         cena 3D: shaders, gramado, gols e rede, estádio, torcida,
                  pessoas (corpo, rosto, passada capturada, chute, queda),
                  bola, troféus, palco da premiação, sombras, céu e chuva,
                  níveis de qualidade
  career/         Modo Carreira (dados, calendário, saves, menu, criação, hub)
  competitions/   motor das competições (liga, mata-mata, grupos + mata-mata)
  tournament/     Modo Torneio (modelos do jogo, criador, hub, saves)
  scenario/       Criador de Cenários (modelo, validação, cópia de clubes,
                  saves, menu e editor)
  celebration/    tela do campeão (troféu 3D, confete nas cores do clube)
  customization/  Personalização: editores de clubes, estádios, jogadores,
                  equipamentos, sons e biblioteca de mídia; IA facial
  imports/        validação, conversão, cópia e catálogo de imagens, áudios e
                  modelos 3D
  ads/            catálogo das placas de publicidade e escolha dos anúncios
                  de cada partida
  equipment/      bolas e chuteiras
  leagues/ teams/ players/ storage/ core/   modelo de dados e persistência
data/             universo 2026/27 (ligas, clubes, jogadores, estádios, regras)
assets/           fontes (Barlow, OFL), ícone, textura do gramado (CC0), corpo
                  humano (CC0) e passadas capturadas (CC BY 4.0)
config/           configurações padrão
saves/            dados do jogador (criada pelo jogo, fora do Git)
tests/            testes unitários (rsf_tests)
tools/            pipeline de dados (Python), corpo das pessoas (figure),
                  passadas capturadas (motion) e empacotamento
docs/             plano e relatório da Etapa 2, relatórios das Etapas 2.5 e 3,
                  IA facial, leia-me do pacote Windows
```

## Dados e avaliações

- Participantes, elencos, números, nacionalidades, datas de nascimento, alturas,
  posições, estádios e técnicos vêm de artigos públicos da Wikipédia em inglês
  (consulta em 07/12/2026). Campos não verificados ficam vazios no jogo
  ("Não verificado").
- Atributos (28 por jogador), geral por posição (1–99, com pesos por posição),
  potencial e faixas de avaliação são **estimativas próprias do RSF27**
  (`data/rules/rating_model.json`), não cópias de bases de outros jogos.
- Finanças e calendários de carreira são gerados pelo jogo e identificados como
  estimativas.
- Escudos e uniformes padrão são desenhos provisórios do próprio jogo; o
  jogador pode importar imagens próprias.

## Licenças

Código do jogo: veja o repositório. Bibliotecas, fontes e fontes de dados de
terceiros: [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md). O RSF27 não tem
relação com FIFA, EA Sports, ligas ou clubes.
