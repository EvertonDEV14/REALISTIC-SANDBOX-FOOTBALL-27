# Relatório da Etapa 2 — Sistema de partidas

Versão 0.2.0. Este relatório descreve o que foi implementado na Etapa 2, o que
foi verificado, o que ficou parcial e como compilar e jogar. A Etapa 3 não foi
iniciada.

## 1. Funcionalidades implementadas

### Partida (motor, controles, IA, regras)

- **Física da bola** com passo fixo de 60 Hz (subpassos de 240 Hz): gravidade,
  arrasto, efeito Magnus (curva e *backspin*), quique, rolagem com atrito,
  colisão com traves, travessão e rede.
- **Jogadores**: aceleração, curvas, corrida, energia que cai com o esforço,
  colisões entre jogadores, domínio, proteção de bola.
- **Controles de teclado e mouse** totalmente remapeáveis (tela própria em
  Configurações → Controles, com aviso de conflito): mover, correr, chute com
  força pelo tempo segurado e mira no cursor, chute colocado, rasteiro e
  cavadinha, passe, passe em profundidade, passe alto/cruzamento, troca de
  jogador, desarme, carrinho, pressão, contenção, pressão do companheiro e
  saída do goleiro.
- **IA** de equipe (formação, linhas, apoio, marcação), do portador da bola
  (passe, drible, chute), do goleiro (posicionamento, defesa, mergulho, saída,
  reposição) e de bolas paradas; árbitro e assistentes com posicionamento.
- **Regras**: gol (autor e assistência, gol contra), lateral, escanteio, tiro
  de meta, falta, vantagem, tiro livre com barreira, pênalti, impedimento
  (pode ser desligado), cartões amarelo e vermelho, relógio, acréscimos,
  intervalo, fim de jogo e resumo com estatísticas.
- **Goleiro**: segura, espalma para o lado ou, em chutes altos ou perto da
  trave, desvia por cima do travessão ou junto à trave (escanteio).

### Gráficos e apresentação

- Cena 3D única (gramado, gols, rede, estádio, torcida e jogadores com a
  mesma câmera e iluminação).
- Estádios procedurais (tamanho, distância do campo, cobertura, cantos,
  refletores, corte da grama, cores do clube) ou modelo 3D importado.
- Gols 3D com rede de tecido deformável (massa-mola) que reage aos chutes.
- Jogadores articulados gerados por código, com uniforme, número, rosto,
  cabelo, barba e chuteiras de cada um; animação procedural.
- Sombras planares por refletor ou pelo sol, céu, nuvens, chuva, horários
  (dia, tarde, fim de tarde, noite) e brilho dos refletores.
- Torcida com as cores dos clubes, bandeiras animadas, faixas legíveis e
  reações a gols e lances.
- Apresentação: estádio, entrada dos times pelo túnel, escalações com jogador
  em destaque, câmera de pênalti, HUD (placar e relógio, radar, painéis dos
  jogadores, barra de força, indicador de passe, nomes) configurável.
- Instrução na tela quando o jogador controlado cobra um reinício (saída de
  bola, lateral, escanteio, tiro de meta, tiros livres e pênalti), com as
  teclas configuradas no momento.
- Câmeras: Transmissão, Alta e Próxima, com altura, enquadramento, velocidade
  e zoom ajustáveis.

### Áudio

- Efeitos e ambiente de estádio sintetizados pelo próprio jogo (apito, chute,
  trave, rede, torcida, cânticos), sem gravações de terceiros.
- Hino, canto da torcida e som de gol de cada clube podem ser arquivos
  importados pelo usuário. Volumes separados: geral, música, efeitos, ambiente
  e torcida.

### Personalização (Bloco E)

- **Clubes**: criar e editar identidade, escudo (desenhado ou importado),
  cores, uniformes (cores, padrões, textura), estádio, torcida (densidade,
  bandeiras, faixas), sons e **elenco** (novo jogador, editar, remover os
  criados, completar com jogadores genéricos fictícios identificados como
  "Genérico").
- **Estádios**: criar, editar, restaurar e excluir, com prévia 3D.
- **Jogadores**: dados, posições, 28 atributos com geral por posição e
  gerador por nível, potencial; rosto em três modos (desenhado pelo jogo,
  foto PNG/JPG com tamanho, posição, proporção e opacidade, e IA por
  provedor); cabelo e barba com camadas pintadas (pincel, borracha, balde,
  espelho, desfazer); corpo, luvas e chuteiras; miniface 3D própria.
- **Bolas e chuteiras** (cores, textura, modelos GLB/GLTF/OBJ), **sons do
  sistema** e **biblioteca de mídia**.
- Tudo é gravado em `saves/` e usado automaticamente na próxima partida.

### Desempenho

- Qualidade Mínima, Baixa, Média, Alta, Ultra ou Automática (pela placa de
  vídeo e refinada pelo tempo de quadro medido nas partidas); escala de
  renderização 3D e limite de FPS.
- Torcida desenhada com instâncias na GPU (figura completa no anel inferior e
  simplificada nos superiores).
- Jogadores em dois níveis de detalhe escolhidos pela altura na tela; cada
  jogador desenha só o próprio cabelo, barba e adereço; sombras com a malha
  leve.
- Diagnóstico F3 durante a partida: FPS, tempo real de quadro (e o pior
  recente), lógica, cena, triângulos (também nas sombras), pessoas em cada
  nível de detalhe, torcedores, bandeiras, sombras e resolução da cena.

### Dados e migrações

- Configurações v1 → v2 e catálogo de mídia v1 → v2 migrados sem perder
  valores (com testes). Jogadores, clubes, uniformes e estádios ganharam
  campos novos de forma compatível: arquivos antigos continuam válidos e
  campos desconhecidos são preservados.

## 2. Sistemas que funcionam de verdade (verificados)

- Partida Rápida completa: escolha de liga, clubes, uniformes e escalação →
  apresentação → partida jogável → intervalo → fim de jogo com estatísticas.
- Partidas CPU x CPU completas, deterministas pela semente.
- Editores de clubes, estádios, jogadores, bolas, chuteiras e sons, com
  gravação e uso nas partidas (testado e visto no tour de capturas).
- IA facial: interface independente de provedor; provedor "comando local"
  testado com um programa de teste. Sem provedor configurado, nada é gerado e
  o editor diz isso.

## 3. Sistemas parciais e limitações

- **Modo Carreira**: tem criação, elenco, calendário, classificação,
  mensagens e finanças estimadas, mas não avança o calendário nem joga as
  partidas da temporada (carreira avançada não fazia parte desta etapa).
- **IA facial**: o jogo não inclui modelo de IA. Gera rostos apenas com um
  programa configurado pelo usuário (`docs/FACE_AI.md`). Não há integração
  pronta com nenhum serviço.
- **Controle (gamepad)**: funciona nos menus; a partida usa teclado e mouse.
- **Calibração da IA**: nas partidas CPU x CPU de teste, laterais e
  impedimentos ainda são raros; escanteios passaram a ocorrer (1 a 5 por
  partida) depois da correção do goleiro.
- **Regras** são verificadas pela partida CPU x CPU completa e pelo tour, sem
  testes isolados por regra.
- **Navegador**: a versão web não é gerada nesta etapa. Os shaders têm versão
  GLSL ES e a torcida usa malha única quando não há instâncias.
- **Narração** e **comemorações** não foram implementadas (fora do escopo).

## 4. Arquivos novos e modificados

179 arquivos alterados desde o pacote da Etapa 1, incluindo este relatório e o
novo pacote (cerca de 29,7 mil linhas acrescentadas).

Novos, por pasta:

- `src/match/`: Ball, Kick, Match, MatchRules, MatchEvents, MatchPlayer,
  MatchTypes, MatchAccess, TeamSheetBuilder.
- `src/ai/`: TeamAI, CarrierAI, KeeperAI, SetPieceAI, OfficialsAI, AiCommon.
- `src/controls/`: Bindings, HumanController.
- `src/matchday/`: MatchScreen, MatchSession, MatchBuilder, MatchHud,
  MatchIntro, ViewOptions.
- `src/render/`: Gfx, Shaders, Quality, MatchScene, PitchRenderer, GoalNet,
  BallModel, BootModels, PlayerModel, StadiumModel, CrowdRenderer, CrowdMood,
  Atmosphere, GroundShadows, MatchCamera, SceneText, Minifaces, ModelFile,
  ObjLoader, PreviewStage, VenuePreview.
- `src/audio/`: MatchAudio, MatchSynth.
- `src/customization/`: CustomizeMenuScreen, ClubBrowserScreen,
  ClubEditorScreen, StadiumEditorScreen, PlayerBrowserScreen,
  PlayerEditorScreen, SquadActions, EquipmentScreen, MediaDialogs,
  MediaManagerScreen, EditorWidgets, ColorPicker, FaceAi.
- `src/players/`: Appearance, HairPaint, PlayerFactory.
- `src/imports/`: ImportJob, ModelValidator, SampleFiles.
- `src/equipment/`: Equipment. `src/core/`: Process, SystemInfo.
  `src/menus/`: ControlsScreen.
- `tests/`: test_match, test_matchday, test_customization,
  test_players_face, test_player_factory, test_render_lod.
- `docs/`: ETAPA2-PLANO.md, FACE_AI.md, este relatório.

Modificados: App, Tour, AudioManager, Database, Club, Kit, Stadium, Player,
MediaLibrary, MediaValidator, Settings, Migrations, MatchSetup,
SettingsScreen, MainMenuScreen, PreMatchScreen, TeamSelectScreen, telas da
carreira, Background, FlagAvatarRenderer, Version, CMakeLists.txt,
test_database, README, LEIA-ME do pacote, configurações padrão, script do
pacote e o próprio pacote `download/RSF27-Windows-x64.zip`.

Correção dos campos de texto (feita depois, dentro da Etapa 2):
`src/ui/Widgets.cpp`, `src/ui/Ui.cpp`, o teste novo `tests/test_ui_text.cpp`,
este relatório e o pacote Windows.

## 5. Testes

`./build/rsf_tests --root .` → **53 testes, 21.936 verificações, 0 falhas**.
Os 2 testes de interface abrem uma janela oculta; sem tela (sem `DISPLAY` no
Linux) eles são ignorados com aviso, e o resultado é 53 testes, 21.897
verificações, 0 falhas.

O executável de testes do Windows (`build-win/rsf_tests.exe`, rodado no Wine
com tela virtual) → **53 testes, 21.919 verificações, 0 falhas**. O número de
verificações muda porque, com a mesma semente, a partida CPU x CPU do Windows
não é idêntica à do Linux (compiladores e bibliotecas de matemática
diferentes); em cada plataforma, a mesma semente repete a mesma partida.

Cobrem: física dos chutes (passe rasteiro, passe alto, efeito, finalização),
partida CPU x CPU completa (4 partidas com estatísticas plausíveis e
escanteios) e determinismo, controles (padrão sem conflito, troca e JSON),
câmera, HUD, áudio sintetizado (sem estalos, loops sem salto, WAV),
qualidade automática, migrações de configurações e de mídia, banco de dados
(edições, estádios, elencos), equipamentos usados na partida, modelos 3D
(OBJ, validação de caminhos), IA facial (sem provedor e com programa de
teste), pintura de cabelo, gerador de jogadores, malhas/níveis de detalhe e
campos de texto (continuam em edição depois de selecionados e quando o mouse
passa sobre outro controle).

Além dos testes, o tour automático (`--screenshot-tour`) percorre 71 telas,
dos menus aos editores e à partida (apresentação, jogo, pênalti, escanteio,
pausa, intervalo, fim, CPU x CPU), sem erros. O pacote Windows foi aberto no
Wine (menus, editores, entrada dos times, escalações, partida, pênalti e
partida CPU x CPU); o pacote final repetiu a parte da partida, do estádio ao
CPU x CPU, sem erros no log.

## 6. Desempenho observado

Medido neste ambiente de desenvolvimento, **sem placa de vídeo** (OpenGL
emulado na CPU pelo llvmpipe, 4 núcleos), em 1920x1080, com o diagnóstico F3
durante o tour de capturas. Os valores servem para comparar custos, não
representam um PC com placa de vídeo.

Qualidade **Média** (2 luzes de sombra, textura de sombras 1536, cerca de
26 mil torcedores instanciados, 226 a 289 bandeiras):

| Momento | FPS | Quadro (pior) | Lógica | Cena | Triângulos | Nas sombras | Pessoas completas / leves |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Estádio na apresentação | 7 | 176 ms (259) | 0,12 ms | 176 ms | 2.353.464 | 5.352 | 0 / 3 |
| Escalação (jogadores de perto) | 6 | 179 ms (382) | 0,16 ms | 150 ms | 3.552.024 | 44.936 | 25 / 0 |
| Partida, início | 8 | 119 ms (332) | 0,28 ms | 82 ms | 2.409.560 | 44.936 | 22 / 3 |
| Pênalti | 7 | 137 ms (278) | 0,30 ms | 98 ms | 3.548.744 | 44.936 | 23 / 2 |
| Escanteio | 9 | 114 ms (264) | 0,34 ms | 78 ms | 2.393.324 | 44.936 | 12 / 13 |
| CPU x CPU | 9 | 102 ms (213) | 0,41 ms | 70 ms | 2.400.696 | 45.768 | 16 / 9 |

Qualidade **Mínima** (sem sombras projetadas, só a sombra de contato; rede
estática; cerca de 8,4 mil torcedores com a figura simples; sem bandeiras):

| Momento | FPS | Quadro (pior) | Lógica | Cena | Triângulos | Pessoas completas / leves |
| --- | --- | --- | --- | --- | --- | --- |
| Estádio na apresentação | 19 | 53 ms (94) | 0,04 ms | 19 ms | 191.192 | 0 / 3 |
| Escalação (jogadores de perto) | 14 | 66 ms (212) | 0,09 ms | 20 ms | 451.672 | 21 / 4 |
| Partida, início | 20 | 49 ms (89) | 0,17 ms | 14 ms | 298.104 | 0 / 25 |
| Pênalti | 20 | 50 ms (111) | 0,12 ms | 17 ms | 449.732 | 19 / 6 |
| Escanteio | 21 | 48 ms (58) | 0,23 ms | 14 ms | 298.104 | 0 / 25 |
| CPU x CPU | 23 | 43 ms (62) | 0,15 ms | 11 ms | 299.204 | 1 / 24 |

Pacote Windows final no Wine, no mesmo ambiente (qualidade automática =
Mínima, "renderização por software detectada"): 19 FPS no início da partida,
21 no escanteio e 23 no CPU x CPU; quadro de 44 a 51 ms, lógica de 0,18 a
0,60 ms, cena de 11 a 14 ms, cerca de 300 mil triângulos e 8,4 a 8,5 mil
torcedores.

Na qualidade Mínima, a diferença entre o tempo de quadro e o da cena é o HUD
e a finalização do quadro, que o llvmpipe também faz na CPU.

- A lógica da partida custa menos de 1 ms por quadro; quase todo o tempo é
  desenho da cena.
- Quase todos os triângulos são da torcida e do estádio: as 25 pessoas em
  campo somam no máximo cerca de 65 mil (25 × 2.572).
- Malha por jogador: 5.786 triângulos antes da otimização (todas as variantes
  de cabelo e barba eram enviadas), 2.572 agora no nível completo (qualidade
  Média) e 904 no nível leve; nas sombras, cerca de 900 por pessoa e por luz.
- Neste ambiente a qualidade automática escolhe Mínima (renderizador por
  software detectado).

## 7. Problemas encontrados e corrigidos

- Partidas CPU x CPU sem nenhum escanteio: o goleiro sempre espalmava para o
  campo. Agora desvia por cima do travessão ou junto à trave.
- Cada jogador enviava à GPU todas as variantes de cabelo, barba e adereço.
  Agora só as próprias.
- Saída de bola do time do jogador parecia travada (relógio parado em
  00:00): o jogo esperava a cobrança, mas não dizia isso. Agora o HUD explica
  como cobrar cada reinício.
- "Completar elenco" podia aparecer como "(+0)" com o elenco já completo;
  agora mostra quantos jogadores vai criar e fica desativado, com o motivo,
  quando não falta ninguém.
- Escolher "Foto importada" ou "Feito com IA" sem imagem marcava esse modo de
  rosto para o jogador; agora o modo só muda quando há imagem, e o selo
  "EM USO" mostra qual rosto as partidas usam.
- Botões de ordem das camadas de cabelo renomeados para "Subir" e "Descer".
- Elencos com menos de 11 jogadores bloqueiam a Partida Rápida com aviso e
  indicação de como completar o elenco.
- O diagnóstico F3 mostrava no máximo 100 ms por quadro, porque usava o passo
  limitado da simulação. Agora mostra o tempo real, e a qualidade automática
  também mede o tempo real.
- Campos de texto (nome do treinador, nome do jogador, buscas, editores e
  diálogos) perdiam a seleção ao serem clicados ou ao receberem Enter: a
  edição era cancelada no mesmo quadro em que começava, e as letras digitadas
  acionavam atalhos (A/D trocavam opções, Backspace voltava de tela). Agora o
  campo continua em edição até Enter, Esc ou um clique fora dele. Passar o
  mouse sobre outro controle durante a digitação também não tira mais o foco
  do campo.

## 8. Recursos gráficos

Cena 3D em OpenGL 3.3 (GLSL 330, com variantes GLSL ES), sombreamento por
material, gramado com listras e desgaste, rede de tecido, sombras planares
com até 4 luzes, céu e nuvens, chuva, brilho dos refletores, torcida
instanciada com bandeiras e faixas, jogadores com textura de rosto e cabelo
pintado, minifaces 3D em atlas, modelos importados GLB/GLTF/OBJ para
estádio, bola e chuteiras, cinco níveis de qualidade, escala de
renderização e níveis de detalhe.

## 9. Controles

Veja a tabela no `README.md` (menus e partida) ou a tela Configurações →
Controles, onde todos os comandos da partida podem ser trocados. F3 mostra o
diagnóstico de desempenho na partida.

## 10. Compilar e executar

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
```

```bash
cmake --build build
```

```bash
./build/rsf_tests --root .
```

```bash
"./build/REALISTIC SANDBOX FOOTBALL 27"
```

Pacote Windows (MinGW-w64 a partir do Linux):

```bash
tools/package_windows.sh
```

## 11. Onde está o executável

- Pacote para jogar: `download/RSF27-Windows-x64.zip`. Extraia tudo e abra
  `REALISTIC SANDBOX FOOTBALL 27.exe`.
- Compilação local: `build/REALISTIC SANDBOX FOOTBALL 27` (Linux) ou
  `build/REALISTIC SANDBOX FOOTBALL 27.exe` (Windows).
