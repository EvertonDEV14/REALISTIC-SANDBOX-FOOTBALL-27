# Relatório da Etapa 3

Versão 0.3.0. Este relatório diz o que a Etapa 3 entregou, o que foi
corrigido, como foi testado, o que está incompleto e o que falta.

## 1. Situação de cada item

| Item do documento | Situação |
| --- | --- |
| 2. Modo Carreira de treinador (calendário, coletivas, treinos, mercado, patrocínios, notícias, clubes personalizados) | pronto |
| 3. Modo Torneio (competições do jogo e criador) | pronto |
| 4. Criador de Cenários | pronto |
| 5. Comemorações de títulos | pronto; **refeito nesta entrega** (seção 2) |
| 6. Cenas de gol, pênalti contestado, escanteio, pênalti, cenas estendidas | pronto |
| 7. Rostos e corpos | pendente (seção 7) |
| 8.1 Bibliotecas de animação licenciadas | pendente (seção 7) |
| 8.2 Movimento com peso | parcial: aceleração, freada, inércia, apoio dos pés e inclinação do corpo prontos; reação ao contato sem falta pendente |
| 8.3 e 8.4 *Ragdoll* e volta à animação | pronto |
| 9. Quatro bugs obrigatórios | corrigidos (seção 4) |
| 12. Testes | feitos para tudo o que está pronto (seção 5) |

Carreiras de seleções nacionais não foram implementadas, como o documento
pede ("não implementar carreiras de seleções nacionais nesta etapa").

## 2. Finais de campeonato: entrada, taça e premiação

Vale para toda partida que decide um título com troféu, na Carreira, no Modo
Torneio e em cenários. Amistosos e as outras partidas mantêm a entrada
anterior: um teste compara posições e câmeras com as gravadas antes da
mudança.

### 2.1 Entrada em campo

- O troféu da competição fica no centro do gramado, num pedestal redondo com o
  nome e as cores dela. As fitas do troféu têm as cores dos dois finalistas.
- O árbitro entra à frente, no eixo do túnel, e para junto à taça, com os
  assistentes um passo atrás dele. As duas equipes vêm em filas, uma de cada
  lado, com o capitão à frente, e se alinham dos dois lados.
- As duas torcidas recebem os times com sinalizadores, fumaça e papel picado.

### 2.2 Cena da taça

- Dura 5,00 segundos. A câmera gira em torno do troféu, em foco, com reflexos
  no metal, enquanto os dois times andam ao fundo.
- A caminhada é calculada pelo tempo: não para nem recomeça por causa da cena.
  A câmera volta à transmissão num só movimento.

### 2.3 Palco de premiação

O painel plano e enorme deu lugar a um palco na medida das pessoas:
plataforma com degraus, arco iluminado, asas, torres de luz e a arquibancada
visível por dentro e em volta. A ordem dos textos é **CAMPEÕES**, o nome do
campeonato e a fase (**FINAL**, ou a temporada quando o título é de liga).
Nome, fase, cores e troféu vêm da competição da partida. Nomes compridos
diminuem inteiros, sem esticar as letras.

### 2.4 Entrega do troféu

1. Os campeões sobem e recebem as medalhas, um a um, com o capitão por último.
2. A taça está no pedestal, em destaque.
3. O capitão chega por trás dela, a pega pelas alças, beija, mostra aos dois
   lados e devolve.
4. Com as mãos na base, ele espera com o elenco agachado em volta.
5. Ele a levanta dentro do arco: jatos de faíscas, confete nas cores do
   campeão e o elenco pulando no mesmo compasso.
6. Vêm o plano aéreo com fogos, a volta até a torcida e a foto do time.

Levanta a taça o capitão, se terminou a partida em campo; se não, o próximo na
ordem de capitães do clube e, sem nenhum deles, o jogador de maior avaliação.
Quem foi expulso não sobe ao palco.

### 2.5 Câmeras e controles

- Os três primeiros momentos (apito, alegria e tristeza) escolhem um lado em
  que ninguém fica entre a lente e o assunto. O plano aéreo é calculado pelo
  tamanho real do estádio.
- Entrada: Espaço, Enter, Esc ou clique pula. Cerimônia: Espaço ou clique
  passa ao momento seguinte; Enter ou Esc vai à tela do campeão. Os dois
  funcionam em qualquer instante.

### 2.6 Defeitos corrigidos nas finais

- Jogador na frente da lente no apito final: 14 casos em 67 finais medidas; 0
  em 181 depois da correção.
- Árbitro filmado de costas quando recuava ao apitar.
- Figuras que nasciam umas sobre as outras depois de um corte; antebraços
  através do vizinho e do pedestal.
- Taça com um tranco no meio da subida (4,5 m/s; agora no máximo 3,1 m/s) e
  longe da boca no beijo (5,7 cm; agora no máximo 2,2 cm).
- Rosto do capitão tapado pelo troféu.
- Mãos do capitão sempre a 0,2 m da base da taça, qualquer que fosse o modelo.
- Medalhas desenhadas escuras quando o pedestal estava em cena.
- Piso do palco estourado no branco sob os refletores; enfeites invisíveis em
  competições de cores claras.
- Boca do túnel vista como uma cunha preta atrás do palco.
- Bandeiras da torcida pretas quando vistas de baixo.

### 2.7 Arquivos das finais

Criados:

| Arquivo | Conteúdo |
| --- | --- |
| `src/matchday/FinalEntrance.cpp` | entrada dos times numa final e cena da taça |
| `src/matchday/CeremonyPlaces.hpp` | lugares de cada um no palco |
| `src/matchday/TrophyDelivery.cpp` | medalhas, taça nas mãos do capitão, olhares |
| `src/matchday/ClearShot.hpp`, `.cpp` | lado livre para a câmera (cerimônia e cenas da partida) |
| `src/render/CeremonyStage.hpp`, `.cpp` | pedestal da taça e pórtico do túnel |
| `src/render/PodiumModel.hpp`, `.cpp` | palco: degraus, arco, asas, torres, textos |
| `src/render/MetalParts.hpp`, `.cpp` | peças de metal do troféu e do pedestal |
| `src/render/PrintTools.hpp`, `.cpp` | letras e enfeites impressos no palco e no pedestal |
| `tests/test_final_entrance.cpp` | entrada e cena da taça |
| `tests/test_podium.cpp` | palco |
| `tests/test_trophy_delivery.cpp` | entrega do troféu |
| `tests/test_finals_everywhere.cpp` | todas as competições, posições reais, todos os estádios |

Modificados:

- `src/matchday/`: `TitleCeremony`, `MatchIntro`, `MatchBuilder`,
  `MatchScreen`, `MatchHud`, `Cinematics`.
- `src/render/`: `Ceremony.hpp`, `CeremonyRenderer`, `TrophyModel`,
  `PlayerModel`, `StadiumModel`, `CrowdMood`, `GroundShadows`, `MatchScene`,
  `Shaders`.
- `src/match/`: `MatchCeremony.cpp`, `MatchPlayer.hpp`, `Match.cpp`,
  `Kick.hpp`, `MatchAccess.hpp` (os três últimos só para o chute encenado da
  turnê de capturas).
- `src/app/Tour.cpp` e `tests/test_title_ceremony.cpp`.

## 3. O resto da Etapa 3

**Modos de jogo**

- Motor de competições único (`src/competitions`): pontos corridos, mata-mata
  e grupos + mata-mata, com desempates, ida e volta, prorrogação e pênaltis
  simulados. Carreira, torneios e cenários usam o mesmo.
- Carreira: calendário com liga, copa nacional e copa internacional; partidas
  em 3D ou simuladas; condição física, lesões e suspensões; mercado com
  propostas, empréstimos e renovações; patrocínios fictícios com metas;
  coletivas que mudam moral, diretoria e torcida; treinos; notícias escritas a
  partir do que acontece; temporadas seguidas.
- Modo Torneio: as competições do jogo ou um torneio criado (formato, regras,
  participantes, cores, troféu, estádio da final), até a tela do campeão.
- Criador de Cenários: ligas com acesso e rebaixamento, clubes transferidos,
  copiados ou criados e competições próprias, sem alterar o universo do jogo.

**Partida e cenas**

- Falta com mira, ponto de contato na bola e linha de trajetória; pênalti com
  seis estilos e círculo de precisão; tática na pausa com formação livre.
- Diretor de cenas: cartões, comemorações controladas pelo jogador, chances
  perdidas, reclamação do pênalti, preparação de faltas, escanteios e
  pênaltis; cenas estendidas nos momentos importantes.
- Replays do gol e da falta com várias câmeras e câmera lenta.
- Relógio a 1 segundo de jogo por segundo real nas paradas mostradas.
- Quedas físicas (*ragdoll*) nas faltas, com recuperação e volta à animação.
- Movimento com peso: arrancada, freada e curva dependem do físico, do fôlego
  e do gramado molhado; os pés não escorregam no apoio.
- Placas de publicidade personalizáveis e faixas da torcida com imagem.

## 4. Bugs corrigidos fora das finais

Os quatro do documento:

1. Comemoração do gol instantânea: agora há um momento de reação e o jogador
   controla o autor do gol.
2. Rede presa ao goleiro depois do gol: a rede ia até 3,1 m com ele; agora
   balança 0,08 a 0,12 m.
3. Câmera do replay que perdia o lance: enquadra a bola, o passe, o batedor e
   o goleiro.
4. Cartão visto só de lado: o árbitro o mostra de frente para o jogador e para
   a câmera.

Outros:

- Resultado de uma partida 3D do torneio perdido ao voltar ao menu.
- Replay em câmera lenta com as pernas em velocidade normal.
- Corpo caído arremessado a dezenas de metros quando havia gente encostada.
- Propostas de patrocínio que venciam antes do primeiro dia da temporada.
- Terceira recusa do mesmo clube que nunca encerrava as negociações.
- Expulso que sumia do campo; minifaces de goleiros mal enquadradas;
  arquibancadas que sumiam em planos distantes.

## 5. Testes

A suíte tem 407 testes e cerca de 2,6 milhões de verificações, sem falhas.

O que foi medido nas finais:

| Medida | Resultado |
| --- | --- |
| cena da taça | 5,00 s; troféu à vista em 100% dos quadros da entrada |
| menor distância entre duas pessoas na entrada | 0,74 m |
| menor distância ao eixo do pedestal na entrada | 2,35 m |
| alguém na frente da lente no apito, na alegria e na tristeza | 0 em 181 finais |
| corpos sobrepostos na entrega | no máximo 4,4 cm (antebraços de vizinhos que pulam) |
| mãos do capitão até o lugar delas na taça | no máximo 2,9 cm |
| pular em instantes sorteados | 14 cerimônias, sem erro |
| 30, 60 e 144 quadros por segundo | a cerimônia dura 86,2, 86,0 e 85,9 s |
| competições | as 7 do jogo e uma criada: nome, fase, cores e troféu próprios |
| estádios | 12 combinações de tamanho, distância e cobertura |
| palco, custo | 8.130 triângulos; carregamento 0,27 a 0,39 s maior, só em partidas com cerimônia |

A turnê de capturas joga uma final e uma partida comum no jogo de verdade; as
fotos foram conferidas uma a uma.

As medidas de tempo vieram de uma máquina sem placa de vídeo. O desempenho em
quadros por segundo num computador de jogador não foi medido; `F3` mostra o
tempo de quadro durante a partida.

## 6. Limitações

**Finais**

- Nas apresentações curta e normal (10 e 18 s), com as Cenas estendidas
  desligadas, dois ou três jogadores já estão parando no fim da cena da taça.
- As expressões vêm da cabeça, dos braços e do corpo: as figuras não têm
  músculos do rosto.
- Quando o capitão mostra a taça ao lado oposto à câmera, o rosto dele vira
  por um instante (12 a 15% dessa tomada).
- Os fogos de artifício não têm som próprio.
- O palco projeta só uma sombra suave no gramado; arco, torres, pedestal e
  troféu projetam sombra de verdade.

**Partida**

- A partida 3D não tem prorrogação nem disputa de pênaltis: num empate de
  mata-mata, as duas são simuladas, e o jogador é avisado.
- Toda falta derruba quem a sofre, e os choques sem falta não têm reação na
  animação.
- O cansaço quase não aparece: os jogadores terminam a partida com o fôlego
  cheio.
- O *ragdoll* roda no desenho: a partida decide quem cai e onde fica, a física
  decide como o corpo cai. Um corredor pode passar em parte por cima de quem
  está deitado.
- Nas partidas normais não há técnicos nem reservas no banco.

**Modos de jogo**

- Não há rebaixamento nas ligas originais, porque os dados não têm segunda
  divisão. Cenários têm.
- As copas nacionais e a internacional são formatos do RSF27, não competições
  oficiais. Troféus, patrocinadores e jornalistas são genéricos ou fictícios.
- Atributos, valores e salários são estimativas do jogo.

## 7. O que falta

- 8.2: reação ao contato sem falta (cambalear ou cair conforme a carga),
  cansaço, desvio de quem está no caminho e jeito de correr de cada um.
- 7.1 e 7.4: rostos com testa, maçãs, mandíbula, nariz, boca, orelhas e
  pálpebras modelados.
- 7.2 e 7.3: mãos com dedos e proporções próprias de cada jogador.
- 8.1: pesquisa das bibliotecas de animação com licença compatível.
- Confusão entre jogadores nas cenas de cartão.
