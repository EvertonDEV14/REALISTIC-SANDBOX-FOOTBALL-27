# Relatório da Etapa 2.5 — Refinamento do sistema de partidas

Este relatório descreve o que foi corrigido e melhorado na Etapa 2.5, como
cada item foi verificado e o que ainda falta. A Etapa 3 não foi iniciada e
nenhuma comemoração foi implementada. O projeto da Etapa 2 foi mantido: as
mudanças foram feitas nos sistemas existentes, em commits separados, sem
apagar arquivos nem reescrever o motor da partida.

Cada bug foi investigado até a causa antes da correção. Os números citados
foram medidos pelos testes automáticos ou por partidas CPU x CPU no momento
de cada mudança.

## 1. Critérios de conclusão (seção 18)

| Critério | Situação | Como foi verificado |
| --- | --- | --- |
| Gramado aprimorado | Concluído | Textura CC0 por nível gráfico, faixas de corte e linhas; `test_pitch_grass` (3 testes) renderiza o campo e mede a legibilidade das linhas e da textura em 640x360, 1280x720 e 1920x1080 de dia, e em 1280x720 ao pôr do sol e à noite |
| Passes mais fortes e equilibrados | Concluído | Modelo único de passe; `test_passes` (6 testes): tempos por tipo e distância, força, pressão, atributos |
| Bola nas mãos do goleiro | Concluído | `match/BallHold`; `test_ballhold` (7 testes): mãos na bola, desenho igual à simulação, sem saltos |
| Bola nas mãos no lateral | Concluído | Mesmo sistema; testes de lateral em `test_ballhold` e `test_ground_contact` |
| Caminhada e corrida aprimoradas | Concluído | Locomoção nova (`render/Gait`); `test_player_gait` (4 testes) |
| Redução do deslizamento | Concluído | Pé apoiado: de 0,8 m/s (andando) e 7 m/s (correndo) para média de 0,004 a 0,010 m/s e máximo de 0,031 m/s |
| Animações de futebol aprimoradas | Concluído, com limitação | Chutes, carrinho, cabeceio, domínio e bola nas mãos; `test_player_actions`. Animações procedurais próprias (ver seção 12) |
| Defesas e mergulhos dos goleiros | Concluído | Mergulho físico com impulsão e mãos no ponto do motor (≤ 3 cm); `test_keeper` (10 testes) e `test_ground_contact` |
| Modelos dos jogadores aprimorados | Concluído, com limitação | Malha anatômica nova, juntas suaves e materiais; `test_render_lod` (3 testes). Modelos procedurais próprios (ver seção 12) |
| Modelos da torcida aprimorados | Concluído | Torcedores variados em 3 níveis de detalhe instanciados; `test_crowd_models` (4 testes) |
| IA dos goleiros corrigida | Concluído | Bissetor, profundidade contínua, reação ao chute; cenários das imagens de referência em `test_keeper` |
| Posicionamento em tiros de meta, faltas e pênaltis | Concluído | `match/RestartZones`; `test_restarts` (11 testes) e tour com os dois casos das imagens |
| Proximidade do goleiro e pequena área | Concluído | Zona de 2 m em volta do goleiro com a bola e área no tiro de meta; `test_restarts` |
| Câmera de escanteio corrigida | Concluído | `matchday/CameraDirector`; `test_camera` (6 testes): escanteio nos quatro cantos, cruzamento acompanhado e volta ao jogo sem corte |
| Câmera de pênalti corrigida | Concluído | Estados de preparação a retorno; `test_camera`: pênalti convertido, para fora e defendido com a bola viva |
| Apresentação de gols aprimorada | Concluído | Painel junto ao placar; `test_hud` (3 testes) e passo do gol no tour |
| Mensagens genéricas removidas | Concluído | `test_hud` |
| Minifaces fora só dos painéis inferiores | Concluído | Painéis inferiores sem miniface; escalações, listas e painel do gol mantêm (comparação de capturas antes e depois) |
| Uniforme dos goleiros corrigido | Concluído | Goleiro principal e secundário; `test_kits` (6 testes) |
| Rede mais branca | Concluído | Malha branca de 12 cm com mipmaps próprios; `test_goal_net` |
| Rede com deformação aprimorada | Concluído | Tecido 3D (`render/NetCloth`); `test_goal_net` (10 testes) |
| Rede firme e solta | Concluído | Configurações → Partida → "Rede do gol"; `test_goal_net` |
| Testes executados | Concluído | 152 testes, 0 falhas no Linux e no executável do Windows (seção 10) |
| Aplicativo compilando | Concluído | Linux (GCC 13) e Windows (MinGW-w64), sem avisos no código do jogo (seção 13) |

## 2. Tarefas retomadas e concluídas

Na ordem em que foram feitas (commits no ramo `claude/clever-ritchie-b8xg02`):

1. HUD: gols junto ao placar, sem avisos genéricos e sem minifaces nos
   painéis inferiores (`e972789`).
2. Uniformes dos goleiros nas escalações e na partida (`cff995d`).
3. Passes mais fortes e consistentes (`ad67b8d`, `a65805c`).
4. IA dos goleiros: posicionamento e defesas (`5249660`).
5. Reinícios: zonas de restrição invisíveis e organização das cobranças
   (`eb2e1c4`, `d7a7917`).
6. Câmeras de escanteio e pênalti (`21c0ee3`).
7. Bola nas mãos do goleiro e do lateral (`abffe82`).
8. Fim dos acréscimos pelo contexto da jogada (`d54f898`).
9. Áudio da torcida sem música (`9287500`).
10. Rede do gol a partir das referências (`13dbc03`).
11. Gramado (`5a8e0d1`).
12. Locomoção sem deslizamento (`f905864`).
13. Chutes, carrinho e cabeceio sincronizados com o toque (`d646c29`,
    `e0f85d1`).
14. Domínio no peito e som por contato com a bola (`c491444`, `52d718c`).
15. Corpo sem atravessar o gramado e mergulho do goleiro refeito
    (`956763c`).
16. Modelos dos jogadores e materiais (`d1c0287`, `995a474`).
17. Torcida variada com três níveis de detalhe (`bc8d040`).
18. Verificação dos modelos nos editores e minifaces, com a correção do
    furo no topo da cabeça (`dddbbf6`).
19. Documentação, pacote Windows e este relatório.

## 3. Bugs identificados e corrigidos

**Bola e mãos**

- *Bola atravessando as mãos do goleiro e do cobrador do lateral.* A bola
  segura era desenhada fora das mãos e o braço não a alcançava. Agora há um
  único trajeto da bola nas mãos para a simulação e o desenho, com IK dos
  braços até os lados da bola.
- *Posse "presa" do goleiro alto.* Com a bola no peito acima de 1,2 m, ele
  perdia a posse pela regra do pé e continuava "segurando" uma bola já
  solta (saltos de até 1,65 m). Corrigido junto com o item anterior.
- *Domínio no peito alternando a posse.* A bola podia ser dominada até
  1,6 m, mas a posse era retirada acima de 1,2 m: a posse alternava a cada
  passo e o som de toque se repetia. Medido em 4 partidas: 276 posses
  repetidas antes, 0 depois.

**Goleiros e reinícios**

- *Goleiro mal posicionado (imagens de referência).* Com a bola a mais de
  40 m ele subia para 9 a 14 m da linha; na inversão para a ponta ficava
  fora do eixo; na reação ao chute só se deslocava de lado. Defesas dos
  chutes no alvo, antes → depois: meio-campo 33 % → 100 %; cobertura de
  30 m 0 % → 100 %; inversão para a ponta 0 % → 100 %.
- *Jogador ao lado do cobrador na falta e dentro da área no tiro de meta
  (imagens de referência).* Nada impedia a invasão das distâncias; a
  barreira era escolhida de novo a cada quadro com 0,62 m entre jogadores
  (menos que o corpo); a formação era calculada de onde a bola saiu, não do
  local da cobrança; o goleiro com a bola nas mãos era pressionado.
- *Uniforme do goleiro.* O editor de escalação, o banco, o painel e as abas
  da carreira desenhavam o goleiro com a camisa de linha; o goleiro
  improvisado após cartão vermelho continuava com ela.

**Câmeras e HUD**

- *Escanteio (imagem de referência).* A câmera enquadrava um ponto entre a
  bola e o centro do campo e deixava cobrador e bola sob o HUD; não havia
  acompanhamento do cruzamento.
- *Pênalti (imagem de referência).* A câmera ficava presa atrás da marca
  depois de uma defesa com a bola viva e cortava de volta quando a bola
  saía.
- *Avisos genéricos no centro da tela* (defesa, trave, lateral, escanteio,
  tiro de meta, acréscimos) removidos; faltas, cartões, impedimento,
  vantagem e pênalti viram uma faixa discreta sob o placar.

**Regras e passes**

- *Fim dos acréscimos encerrando no meio de escanteio, falta, lateral ou
  pênalti.* Detalhes na seção 6.
- *Passes lentos e inconsistentes.* O chute resolvia o passe rasteiro por
  uma velocidade de chegada fixa (25 m em 2,9 s) e a IA calculava o tempo
  da bola com outra conta: passes em profundidade perdiam a corrida.
- *Campos de `KickInput` sem valor inicial:* um teste passava sozinho e
  falhava na bateria completa (lixo da pilha).

**Animação e áudio dos contatos**

- *Pés deslizando:* as pernas seguiam um ciclo fixo, sem relação com a
  velocidade do corpo.
- *Corpo atravessando o gramado* (até 0,52 m) na entrada e na saída de
  carrinho, queda, mergulho e levantar; mãos do mergulho a 0,45-0,9 m do
  ponto onde o motor alcança a bola; braço de baixo dentro do gramado.
- *Perna do chute fora de tempo:* a ação aparecia antes de a bola chegar e
  a finalização era cortada logo após o toque (contava do início da ação).
  A previsão do toque acertou 610 de 611 toques em 4 partidas.
- *Som duplicado por contato:* todo chute, cabeceio, arremesso, defesa e
  bloqueio também tocava o som de pé na bola; o evento de defesa gravava
  "agarrou/espalmou" no campo errado (o som de espalmar nunca tocava).

**Rede, áudio da torcida e modelos**

- *Rede que nunca voltava ao repouso:* posições absolutas perto de
  x = 52,5 m, onde o float só resolve cerca de 4 µm; e *bola que voltava
  do gol a 8 m/s* (amortecimento só na ida). Detalhes na seção 7.
- *Torcida soando como música:* melodia fixa e bateria em grade perfeita.
  Detalhes na seção 5.
- *Modelos:* calção com aparência de fralda, "bolas" nos ombros e faixa no
  cabelo crespo. O casco que mantém o corpo fora do gramado usava 98
  direções: o bico da sola e os vértices de juntas dobradas ficavam até
  2 mm abaixo do previsto (o teste de mergulho falhava com -6,1 mm). Agora
  usa 1000 direções.
- *Furo no topo da cabeça,* encontrado ao comparar as telas dos editores
  antes e depois do modelo novo. A raiz quadrada de `cos(lat)`, que é
  levemente negativo nos polos em float, gerava vértices inválidos (NaN) no
  topo e sob o queixo da cabeça e no topo de todos os cabelos; a placa de
  vídeo não desenha esses triângulos. Visto de cima (editor de cabelo,
  câmera de TV), aparecia um furo.

## 4. Melhorias realizadas

### Gramado (item 3)

- Detalhe do gramado a partir do material "Grass 005" do ambientCG (CC0),
  processado para manter só as variações de poucos centímetros, sem
  repetição visível.
- Resolução por nível gráfico (Mínimo: cores lisas; Baixo 256 px; Médio
  512 px; Alto e Ultra 1024 px). A partir do Médio, uma segunda camada mantém
  a textura visível na câmera de TV.
- Faixas de corte com borda macia e irregular, contraste que depende do
  ângulo de visão, cores recalibradas pelas referências e linhas mais
  nítidas de longe.

### Passes (item 4)

- Um só modelo de passe para o chute, a IA e o assistente do jogador:
  velocidade pela distância, força, técnica, pressão e tipo de passe.
- Passes 20 a 25 % mais rápidos (15 m em 1,5 s; antes 1,9 s). A IA passa
  na trajetória do companheiro em movimento.

### Bola nas mãos (item 5)

- **Goleiro:** pega a bola onde ela chega e a leva ao peito; em bola
  rasteira agacha e a recolhe; após o mergulho levanta abraçando a bola;
  reposição com a mão ou com o pé.
- **Lateral:** o cobrador pega a bola com as duas mãos, leva atrás da
  cabeça e solta à frente da testa, com os dois pés no gramado.

### Animações (item 6)

- **Locomoção:** cada pé fica preso no gramado enquanto apoiado, rolando do
  calcanhar à ponta. Passada e cadência acompanham a velocidade real, com
  valores de estudos de marcha. Passos laterais do goleiro sem cruzar as
  pernas; braços e quadril acompanham a passada.
- **Futebol:** o pé de apoio desce ao lado da bola e fica parado; a perna é
  cronometrada pela previsão do motor e chega à bola exatamente no toque;
  chute com aceleração até a bola (pé a ~20 m/s no chute, antes ~8 m/s);
  cabeceio com a cabeça indo à bola.
- **Goleiros:** mergulho lateral refeito (impulsão no pé do lado do
  mergulho, corpo esticado até as mãos do motor, mais deitado quanto mais
  baixa a bola, queda de lado e levantar); abafa frontal; mergulho com
  impulsão real na física (pico de 3,8 a 5 m/s pelos atributos).
- **Contato com o chão:** nenhuma parte do corpo atravessa o gramado no
  carrinho, na queda, no mergulho e ao levantar (casco de 1000 direções;
  todas as quedas, mergulhos e carrinhos a exatamente -4 mm).
- **Animações externas (itens 6.4 e 6.5):** Mixamo, Rokoko e ActorCore
  foram pesquisados como referência, mas os downloads exigem conta nesses
  serviços e nenhum arquivo foi baixado ou incluído. Nenhuma animação de
  outros jogos foi usada. As animações são procedurais, feitas para o
  esqueleto do RSF27.

### Modelos (item 7)

- **Jogadores:** cabeça com crânio, mandíbula, maçãs do rosto, nariz e
  orelhas; 9 cabelos e 5 barbas crescidos sobre a cabeça; tronco, ombros,
  cotovelos, mãos com polegar, joelhos, meiões e chuteiras com sola plana.
  Calção em duas metades. Juntas suaves com dois ossos por vértice.
  Materiais no shader: pele com luz que atravessa, tecido com brilho
  rasante, cabelo com realce, sola escura. Nível leve com menos detalhes.
  As minifaces e os editores usam o mesmo modelo.
- **Torcida:** três malhas próprias por bloco de assentos, escolhidas pela
  altura dos torcedores na tela:
  - perto: rosto, mãos, gola, 4 cabelos e boné, cachecol listrado;
  - médio: membros arredondados;
  - longe: caixas só com as faces vistas do campo.

  Cada torcedor varia físico, altura (crianças, mulheres, homens), pele,
  cabelo (inclusive grisalho e raspado), mangas, jaqueta aberta, cachecol
  nas cores do clube, calça e tênis. Todos ficam sentados no assento e
  reagem ao jogo: levantam no seu momento, aplaudem, erguem os punhos,
  pulam no gol, baixam a cabeça na tristeza e acompanham a bola. O desenho
  é instanciado e os blocos fora da câmera não são desenhados. Mínima e
  Baixa usam só o nível longe.

### IA dos goleiros (item 8)

- Posição no bissetor do ângulo entre a bola e as traves, com
  profundidade contínua (1,5 m na entrada da área, 4 m com a bola a 40 m,
  no máximo cerca de 7 m).
- Cobertura do primeiro poste nos cruzamentos e saída no um contra um só
  com o atacante livre.
- Na finalização, o goleiro busca o primeiro ponto alcançável da
  trajetória e recua nas bolas por cobertura. A reação depende dos
  reflexos e da visão tapada.

### Reinícios (item 9)

- Zonas proibidas invisíveis por tipo de reinício: 9,15 m na falta e no
  escanteio; área no tiro de meta; área, meia-lua e atrás da marca no
  pênalti; 2 m no lateral; próprio campo na saída; 2 m em volta do goleiro
  com a bola. Valem para todos, inclusive o jogador humano, e somem quando
  a bola entra em jogo.
- A cobrança espera todos saírem das zonas (no máximo alguns segundos).
- A barreira é escolhida uma vez, ombro a ombro.

### Câmeras (item 10)

- **Escanteio:** mostra bola, cobrador, gol, pequena área e marca do
  pênalti na parte livre do HUD e acompanha o cruzamento.
- **Pênalti:** segue os estados preparação, cobrador posicionado,
  execução, acompanhamento da bola, resultado e retorno, com movimentos
  suaves em vez de cortes.

### HUD (itens 11 e 12)

- "GOL!" com o clube saindo de baixo do placar, depois um painel com
  escudo, miniface, nome, minuto e gols do jogador na partida (pênalti e
  gol contra indicados).
- O clube que marcou se destaca no placar.
- Painéis inferiores sem miniface (escudo, número, nome, posição e energia
  continuam).

### Uniformes dos goleiros (item 13)

- Goleiro principal e secundário por clube, gerados quando faltam
  (inclusive em clubes personalizados) e salvos.
- Escolha conjunta, distinta dos jogadores de linha e um do outro.
- Linha do goleiro na tela de uniformes. O árbitro escolhe uma cor
  distinta também dos goleiros.

### Rede (item 14) — ver seção 7

## 5. Áudio da torcida

**Causa.** Os cânticos sintetizados eram uma melodia fixa (notas afinadas
em sol maior) sobre uma bateria em grade perfeita num laço de 8 s. A
análise do espectro mostrava tom sustentado em 62 a 71 % do tempo, como
uma trilha musical.

**O que mudou** (`audio/CrowdChant`, `audio/CrowdDirector`,
`audio/SynthDsp`):

- **Bateria de torcida organizada** tocada por pessoas: surdos de
  primeira, segunda e terceira, bumbo, caixas e repiques. Cada ritmista tem
  tempo que oscila, atraso e força próprios; há chamada do repique,
  convenções, virada, breque com o grito "Ê!" e silêncio para recomeçar.
- **Canto sem notas:** grupos de vozes destreinadas gritando sílabas em
  ritmo, cada uma no seu tom, com palmas, posicionadas no estádio
  (distância, ar, ecos, reverberação).
- **Reações** (rugido, lamento, susto, aplausos, vaias, olé) em três
  versões cada. O diretor não repete a mesma versão seguida, varia tom e
  volume, dá prioridade ao que importa (gol > susto > lamento > vaia/olé >
  aplauso) e esmaece a reação substituída em vez de empilhar sons.
- **Intensidade dinâmica:** sobe rápido no perigo e acalma devagar. A
  torcida que sofre o gol se cala e volta aos poucos. As duas baterias se
  revezam sem tocar juntas. Há "olé" em sequências de passes e festa no
  pênalti marcado.
- **Som da bola:** um só som por contato (sem toque de pé somado a chute,
  arremesso, defesa ou bloqueio).

**Verificação.** Um detector de melodia mede menos de 15 % de tom
sustentado em todos os laços e reações. Como controle, ele mede 78 % numa
melodia real. Os testes também cobrem bateria humanizada, versões
diferentes, intensidade, gol, revezamento sem sobreposição em 12 minutos e
reações sem acúmulo. 200 s de partida em tempo real com dispositivo de som
nulo mostraram revezamento correto e nenhuma parada fora do silêncio.

## 6. Encerramento nos acréscimos

**Causa.** O fim do tempo só considerava "perigo" com a bola a mais de
25 m no ataque ou um chute no ar. Mesmo assim encerrava 40 s de relógio
depois do tempo: com o relógio acelerado, isso dava cerca de 4 s reais,
menos do que leva para cobrar um pênalti. Escanteio, falta e lateral nem
eram considerados.

**O que mudou** (Regras 7 e 14). Esgotado o tempo (45 min + acréscimos +
tempo perdido durante eles), o árbitro encerra no primeiro momento em que
nada está acontecendo:

- **Ataque no terço final** (ou contra-ataque em velocidade): continua até
  a bola sair, ser recuperada ou afastada pela defesa, ou ficar nas mãos do
  goleiro.
- **Bola no meio-campo sem ataque:** encerra na hora.
- **Bolas paradas:** escanteio, e falta ou lateral no terço de ataque, são
  cobrados e a jogada é concluída. Tiro de meta, bola ao chão, falta ou
  lateral no meio-campo ou na defesa encerram.
- **Pênalti:** é sempre cobrado; o tempo termina quando a cobrança se
  completa, sem rebote.
- **Chute no ar:** o desfecho é aguardado.
- **Gol depois do tempo:** encerra após o gol, sem nova saída.

Para não haver acréscimo infinito, os limites são 20 s para um ataque e
10 s para a jogada de uma bola parada. Depois de 60 s, só um chute já dado
ou um pênalti são aguardados. O apito final soa uma vez e é o último
evento da partida.

**Verificação.** `test_halfend` (10 testes): meio-campo, ataque em
andamento, defesa recupera, goleiro segura, ataque sem fim, pênalti com
gol e com defesa, tempo perdido, escanteio, falta e lateral no ataque e na
defesa, gol após o tempo e apito único. As partidas CPU x CPU também
verificam essas regras.

## 7. Rede do gol a partir das referências

A rede foi refeita a partir de "NOVA REDE DO GOL REFERENCIA 1.png", do
vídeo "REFERENCIA 2" e das duas imagens enviadas depois.

- **Geometria:** formato em caixa, com fundo vertical a 2 m da linha e teto
  que cai entre o travessão e a corda do fundo. As laterais são costuradas
  ao fundo e ao teto. Dois postes escuros atrás dos cantos têm cabo até a
  rede, e há armação branca no chão.
- **Fios:** malha quadrada branca de 12 cm, com textura de mipmaps próprios
  que mantêm os fios visíveis de longe, e iluminação de fio no shader.
- **Movimento:** tecido 3D com subpassos. Os fios só resistem à tração e há
  puxão de volta à forma pendurada. A bola da partida empurra os nós pelo
  lado em que está, então a deformação muda com a velocidade, o ponto e a
  direção do chute. O impulso se propaga, a rede oscila, amortece e volta à
  forma.
- **Firme ou solta** (Configurações → Partida → "Rede do gol"):
  - firme cede menos e volta rápido;
  - solta deixa a bola entrar mais fundo e balança mais.

  Arquivos antigos ou valores inválidos usam "solta". O teto da física da
  bola usa a mesma queda do tecido.
- **Custo:** cerca de 0,13 ms (Baixa) a 0,6 ms (Ultra) por quadro com a
  bola na rede, zero com a rede parada. A qualidade Mínima mantém redes
  estáticas.

`test_goal_net` (10 testes) cobre:

- geometria contra as referências e textura;
- equilíbrio e repouso;
- impacto, propagação, oscilação e retorno;
- bola nos quatro cantos: a rede segura a bola, cede no canto atingido e
  volta à forma, nas duas tensões;
- firme x solta, força e direção;
- bolsão da física, custo e configuração.

## 8. Recursos externos e licenças

| Recurso | Uso | Licença |
| --- | --- | --- |
| ambientCG "Grass 005" | Detalhe do gramado (`assets/textures/grass_detail.jpg`, processado por `tools/textures/make_grass_detail.py`) | CC0 1.0 Universal; registrado em `THIRD_PARTY_NOTICES.md` e `assets/textures/grass_detail-CC0.txt` |
| raylib 5.5, nlohmann/json, fontes Barlow | Sem mudança desde a Etapa 2 | zlib/libpng, MIT, SIL OFL 1.1 |

- **Sem gravações de terceiros:** todos os sons da partida são sintetizados
  pelo próprio jogo. Cada clube ou estádio pode importar gravações do
  próprio usuário (hino, canto, som de gol).
- **Sem modelos ou animações externas:** Mixamo, Rokoko, ActorCore,
  Sketchfab e CGTrader serviram apenas de referência. Baixar desses
  serviços exige conta (e, em parte, compra), e nada foi baixado.
  Nenhum arquivo de outros jogos foi usado.
- **Referências enviadas** (imagens, GIFs e vídeo): foram usadas só para
  análise e comparação. Não estão no repositório nem no pacote.

## 9. Arquivos e componentes modificados

115 arquivos alterados desde o fim da Etapa 2 (cerca de 16,2 mil linhas
acrescentadas e 2 mil removidas), sem contar este relatório e o pacote.

**Novos:**

- `src/match/`: BallHold (bola nas mãos), RestartZones (zonas dos
  reinícios).
- `src/matchday/`: CameraDirector (estados da câmera).
- `src/render/`: Gait (locomoção), NetCloth (tecido da rede).
- `src/audio/`: CrowdChant (bateria e canto), CrowdDirector (reações e
  intensidade), SynthDsp (síntese e acústica).
- `assets/textures/`: grass_detail.jpg e o aviso CC0.
- `tools/textures/make_grass_detail.py`.
- `tests/`:
  - partida: test_halfend, test_restarts, test_passes, test_keeper,
    test_ballhold;
  - câmera e HUD: test_camera, test_hud, test_kits;
  - áudio: test_crowd_audio, test_crowd_director, test_ball_sounds;
  - cena: test_goal_net, test_pitch_grass, test_crowd_models;
  - animação: test_player_gait, test_player_actions, test_ground_contact;
  - TestWindow (janela compartilhada dos testes).

**Modificados:**

- `src/match/`: Ball, Kick, Match, MatchRules, MatchPlayer, MatchEvents,
  MatchTypes, MatchAccess, TeamSheetBuilder.
- `src/ai/`: KeeperAI, SetPieceAI, TeamAI, CarrierAI.
- `src/controls/`: HumanController.
- `src/matchday/`: MatchScreen, MatchHud, MatchSession, MatchBuilder,
  ViewOptions.
- `src/render/`:
  - jogadores e torcida: PlayerModel, CrowdRenderer, CrowdMood;
  - campo e gol: GoalNet, PitchRenderer, MatchScene, MatchCamera;
  - base: Shaders, Quality, Gfx, Atmosphere.
- `src/audio/`: MatchAudio, MatchSynth.
- Telas e dados:
  - `src/quickmatch/`: KitSelectScreen, LineupScreen, MatchSetup,
    PreMatchScreen;
  - `src/ui/`: LineupEditor;
  - `src/career/`: CareerHubScreen e abas do hub;
  - `src/menus/`: SettingsScreen;
  - `src/storage/`: Settings;
  - `src/teams/`: Club, Kit.
- `src/app/Tour.cpp`, `config/default_settings.json`.
- Testes: test_match, test_matchday, test_render_lod, test_ui_text.
- Documentação: README.md, THIRD_PARTY_NOTICES.md,
  docs/LEIA-ME-WINDOWS.txt, este relatório.
- Pacote: `download/RSF27-Windows-x64.zip`.

**Compatibilidade dos dados:**

- Configurações ganharam `match.netTension` (sem o campo, vale "solta").
- Clubes ganharam o uniforme secundário do goleiro, gerado e salvo quando
  falta.
- Arquivos antigos continuam válidos.

## 10. Testes executados e resultados

**Bateria completa** (`./build/rsf_tests --root .`, Linux, com tela
virtual): **152 testes, 32.617 verificações, 0 falhas**. No fim da Etapa 2
eram 53 testes e 21.936 verificações.

Os testes obrigatórios da seção 15 e da mensagem de continuidade estão
cobertos assim:

- **Áudio da torcida:** sem melodia, bateria humanizada, variação de
  intensidade e eventos, revezamento e sobreposições (`test_crowd_audio`,
  `test_crowd_director`); um som por contato (`test_ball_sounds`).
- **Encerramento nos acréscimos:** meio-campo, ataque, falta, pênalti,
  escanteio, lateral, nada antes da hora, apito único (`test_halfend`).
- **Redes:** geometria contra as referências, comportamento no gol, bola
  nos quatro cantos, física e custo (`test_goal_net`).
- **Passes, goleiros, reinícios, câmeras, HUD, uniformes:** `test_passes`,
  `test_keeper`, `test_restarts`, `test_camera` (escanteio; pênalti
  convertido, para fora e defendido), `test_hud`, `test_kits`.
- **Bola nas mãos e contato com o chão:** `test_ballhold`,
  `test_ground_contact`.
- **Animações:** pés apoiados, passada, sola nunca abaixo do gramado,
  chutes, carrinho e cabeceio (`test_player_gait`, `test_player_actions`).
- **Modelos:** malha do jogador sem vértices inválidos e cabeça fechada no
  topo (teste novo, falhava antes da correção), variantes e níveis de
  detalhe (`test_render_lod`); torcida (`test_crowd_models`).
- **Regressões:** 8 partidas CPU x CPU completas são acompanhadas passo a
  passo: posições válidas, ninguém segurando uma bola que já saiu, bola nas
  mãos sem saltos, um só apito final por tempo, na hora certa, e nenhum
  evento depois dele.

**Executável de testes do Windows** (`build-win/rsf_tests.exe`, no Wine
com tela virtual): **152 testes, 32.659 verificações, 0 falhas**. O número
de verificações muda porque, com a mesma semente, as partidas simuladas no
Windows não são idênticas às do Linux (compiladores e bibliotecas de
matemática diferentes); em cada plataforma, a mesma semente repete a mesma
partida.

**Verificação visual (tour automático de capturas)** em 1920x1080:

- Menus, editores e partida (apresentação, jogo, pênalti, escanteio,
  pausa, intervalo, fim, CPU x CPU) nas qualidades Média e Mínima, sem
  erros.
- Comparação lado a lado das telas antes e depois dos modelos novos:
  escalações e elenco (minifaces), editor de jogador (rosto, cabelo,
  corpo), chuteiras, uniformes e torcida nos editores de estádio e de
  clube. Foi assim que o furo no topo da cabeça foi encontrado e
  corrigido.

**Shaders:** todos validados como GLSL ES 1.00 (WebGL) e GLSL 3.30.

## 11. Desempenho (medições)

Medido neste ambiente **sem placa de vídeo** (OpenGL emulado na CPU pelo
llvmpipe), em 1920x1080, com o diagnóstico F3. Os números servem para
comparar custos, não representam um PC com placa de vídeo.

Triângulos por quadro com a torcida nova, nos mesmos enquadramentos do
tour (o momento exato muda com a semente da partida):

| Qualidade | Momento | Antes | Depois |
| --- | --- | --- | --- |
| Média | Estádio na apresentação | 2,35 M | 0,78 M |
| Média | Entrada dos times | 3,51 M | 1,55 M |
| Média | Partida | 2,41 M | 0,85 M |
| Média | Escanteio | 2,39 M | 0,89 M |
| Mínima | Entrada dos times | 425 mil | 100 mil |
| Mínima | Partida | 298 mil | 77 mil |

- Tempo da cena na qualidade Média: estádio 176 → 106 ms; entrada
  124 → 93 ms; partida 82 → 48 ms; escanteio 78 → 69 ms (renderização por
  software).
- Malhas da torcida: 1.346 / 434 / 66 triângulos por torcedor (perto,
  médio e longe).
- Limites por qualidade (altura do torcedor na tela para cada nível):
  Média 110 / 30 px, Alta 80 / 24 px, Ultra 64 / 18 px. Mínima e Baixa usam
  sempre o nível longe.
- Rede com a bola dentro: 0,13 ms (Baixa) a 0,6 ms (Ultra) por quadro.

## 12. Problemas ainda pendentes e limitações

- **Animações procedurais:** não há captura de movimento. Mixamo, Rokoko e
  ActorCore exigem conta e nada foi baixado. As animações são próprias,
  feitas para o esqueleto do jogo, e ficam abaixo de um jogo comercial com
  captura de movimento.
- **Quedas:**
  - nas quedas e no abafa, os joelhos tocam o chão primeiro e a correção de
    chão levanta a figura até 9 cm;
  - o levantar de frente é simples;
  - o cabelo não faz parte do casco de contato (folga de pelo menos 8 cm
    medida nas quedas testadas).
- **Modelos procedurais próprios:** nenhum modelo externo licenciado foi
  usado. Ainda são estilizados, os materiais são discretos e os jogadores
  não projetam sombra sobre o próprio corpo.
- **Áudio sintetizado:** o pedido priorizava gravações reais de
  torcedores, mas o jogo não traz gravações de terceiros: a bateria, o canto
  e as reações são sintetizados. O usuário pode importar gravações
  próprias: canto da torcida por clube (Personalização → Clubes e
  uniformes → aba Sons), som do estádio (Personalização → Estádios) e
  ambiente geral da torcida (Personalização → Sons e músicas). Este
  ambiente não tem placa de som, então o resultado não foi ouvido aqui. A
  verificação foi por análise do sinal e por uma partida em tempo real com
  dispositivo de som nulo.
- **Desempenho:** medido só com renderização por software. Não foi
  possível medir numa placa de vídeo real.
- **Versão web:** não é gerada. No GLSL ES a torcida continua com a malha
  estática única, sem os três níveis de detalhe.
- **Fora do escopo desta etapa** (mantidos como estavam):
  - o Modo Carreira não avança o calendário;
  - o controle (gamepad) funciona só nos menus;
  - narração e comemorações não foram feitas (proibidas nesta etapa).

## 13. Resultado da compilação

- **Linux** (GCC 13.3, CMake 3.28, Release, compilação limpa do zero):
  sem erros e sem avisos no código do jogo e dos testes. Os 11 avisos
  dessa compilação vêm da própria raylib 5.5: o CMake dela define
  `MAX_MESH_VERTEX_BUFFERS` duas vezes ao ler o `config.h` (7 avisos), e
  quatro chamadas ignoram o retorno de `fgets` e `read`. Existem desde a
  Etapa 1 e não foram alterados, por serem código de terceiros.
- **Windows** (MinGW-w64 GCC 13, compilação cruzada pelo
  `tools/package_windows.sh`): sem erros e sem avisos no código do jogo e
  dos testes. O pacote `download/RSF27-Windows-x64.zip` (204 arquivos,
  executável de 7,7 MB) foi gerado depois da última mudança no código do
  jogo.

## 14. Onde está o executável

- **Pacote para jogar:** `download/RSF27-Windows-x64.zip`. Extraia tudo e
  abra `REALISTIC SANDBOX FOOTBALL 27.exe`.
- **Compilação local:** `build/REALISTIC SANDBOX FOOTBALL 27` (Linux) ou
  `build-win/REALISTIC SANDBOX FOOTBALL 27.exe` (Windows, compilação
  cruzada).
