# Relatório da Etapa 3

Versão 0.3.2, de 27 de dezembro de 2026. Este relatório diz o que a Etapa 3
entregou, o que foi corrigido, como foi testado, o que ficou incompleto e o que
falta. Os números vêm de medições feitas no próprio jogo.

1. [Situação de cada item](#1-situação-de-cada-item)
2. [Funcionalidades implementadas](#2-funcionalidades-implementadas)
3. [Finais de campeonato](#3-finais-de-campeonato-entrada-taça-e-premiação)
4. [Bugs corrigidos](#4-bugs-corrigidos)
5. [Testes realizados e resultados](#5-testes-realizados-e-resultados)
6. [Funcionalidades parcialmente implementadas](#6-funcionalidades-parcialmente-implementadas)
7. [Limitações técnicas](#7-limitações-técnicas)
8. [Pendências para a próxima etapa](#8-pendências-para-a-próxima-etapa)
9. [Arquivos criados e modificados](#9-arquivos-criados-e-modificados)
10. [Animações licenciadas: o que foi pesquisado](#10-animações-licenciadas-o-que-foi-pesquisado)

## 1. Situação de cada item

| Item do documento | Situação |
| --- | --- |
| 2. Modo Carreira de treinador (calendário, coletivas, treinos, mercado, patrocínios, notícias, clubes personalizados) | pronto |
| 3. Modo Torneio (competições do jogo e criador) | pronto |
| 4. Criador de Cenários | pronto |
| 5. Comemorações de títulos | pronto (seção 3) |
| 6. Cenas de gol, pênalti contestado, escanteio, pênalti, cenas estendidas | pronto |
| 7. Rostos, corpos e mãos | pronto; as expressões do rosto são poucas (seção 6) |
| 8.1 Animações licenciadas | **parcial**: andar e correr vêm de pessoas capturadas; os movimentos próprios do futebol continuam feitos pelo jogo, porque não foi achada captura deles com licença que permita o uso (seções 6 e 10) |
| 8.2 Movimento com peso | pronto |
| 8.3 e 8.4 *Ragdoll* e volta à animação | pronto |
| 9. Quatro bugs obrigatórios | corrigidos (seção 4) |
| 12. Testes | feitos (seção 5) |

Carreiras de seleções nacionais não foram implementadas, como o documento
pede ("não implementar carreiras de seleções nacionais nesta etapa").

## 2. Funcionalidades implementadas

### 2.1 Modos de jogo

- **Motor de competições** único (`src/competitions`): pontos corridos,
  mata-mata e grupos + mata-mata, com desempates, ida e volta, prorrogação e
  pênaltis simulados. Carreira, torneios e cenários usam o mesmo.
- **Carreira**: calendário com liga, copa nacional e copa internacional;
  partidas em 3D ou simuladas; condição física, lesões e suspensões; mercado
  com propostas, empréstimos e renovações; patrocínios fictícios com metas;
  coletivas que mudam moral, diretoria e torcida; treinos; notícias escritas a
  partir do que acontece; temporadas seguidas.
- **Modo Torneio**: as competições do jogo ou um torneio criado (formato,
  regras, participantes, cores, troféu, estádio da final), até a tela do
  campeão.
- **Criador de Cenários**: ligas com acesso e rebaixamento, clubes
  transferidos, copiados ou criados e competições próprias, sem alterar o
  universo do jogo.

### 2.2 Partida e cenas

- Da primeira parte da etapa, anterior ao documento oficial: falta com mira,
  ponto de contato na bola e linha de trajetória; pênalti com seis estilos e
  círculo de precisão; tática na pausa com formação livre; relógio a 1 segundo
  de jogo por segundo real nas paradas mostradas; placas de publicidade
  personalizáveis e faixas da torcida com imagem.
- Diretor de cenas: cartões, comemorações controladas pelo jogador, chances
  perdidas, reclamação do pênalti, preparação de faltas, escanteios e
  pênaltis; cenas estendidas nos momentos importantes.
- **Confronto antes do vermelho direto**, raro (7 em 160 partidas): um
  companheiro de quem sofreu a falta vai tirar satisfação, os dois se
  empurram e se agarram pela camisa, o árbitro separa, cada lado segura o seu
  e só então sai o cartão. Nunca em amarelo, segundo amarelo, último homem ou
  goleiro.
- **Abraços** depois do gol e do título: os braços chegam às costas um do
  outro, na altura de cada um.
- **Reinícios inteiros**: no lateral, escanteio, tiro de meta, falta e
  pênalti, o cobrador anda até a bola, para, abaixa, pega ou ajeita, vai ao
  lugar e cobra. Quem chega correndo à zona proibida freia e sai andando.
- **Câmeras**: quem importa fica inteiro na tela, entre as barras pretas, e
  cada tomada escolhe um lugar em que ninguém fica na frente da lente. Nenhuma
  dura menos de 1 segundo.
- **Replays** do gol e da falta com várias câmeras e câmera lenta; em cada
  corte, cada jogador aparece na pose em que estava no lance.

### 2.3 Rostos, corpos e mãos (item 7)

- Os jogadores, goleiros, árbitros e membros das comissões usam um corpo
  humano com 33 ossos, mãos com dedos e três níveis de detalhe. A malha vem do
  projeto MakeHuman (domínio público, CC0), vestida para o jogo: camisa, calção,
  meiões, chuteiras, luvas.
- Cada pessoa tem rosto e corpo próprios, gerados de origem, idade, altura,
  porte, músculos e traços, e é sempre a mesma. **Não são retratos** dos
  jogadores reais.
- Rosto com relevo, pálpebras, olhos, dentes e orelhas; nove cortes de cabelo,
  careca, e cinco barbas, com volume.
- Sete expressões ligadas ao que a pessoa faz: boca aberta, sorriso, dentes,
  tristeza, piscar, sobrancelhas para cima e para baixo.
- As mãos encostam onde devem: apito na boca, dedo nos lábios, palma com palma,
  mãos na cabeça, mãos na taça, mãos no peito do adversário.
- O mesmo modelo aparece na partida, no editor, nos retratos e nas minifaces.

### 2.4 Movimento (itens 8.1 e 8.2)

- **Andar e correr de pessoas reais.** Bacia, tronco e braços vêm de 24 homens
  medidos pela Universidade de Bath; o tempo de apoio, o giro do pé, a perna
  no ar e o sobe e desce do quadril foram medidos nas mesmas pessoas. Cada
  jogador mistura o jeito de duas delas. O andar abatido vem da base 100STYLE.
  As duas têm licença CC BY 4.0, com crédito na tela Sobre e em
  `THIRD_PARTY_NOTICES.md`.
- **Peso.** Arrancada, freada e curva dependem do físico, do fôlego e do
  gramado molhado. Girar tem inércia. O pé apoiado fica onde pisou, e o pé no
  ar acompanha o corpo aos poucos.
- **Contato.** Cada esbarrão abala o equilíbrio: a pessoa balança, abre os
  braços e perde passada; só cai quem não consegue mais se equilibrar. Dois
  que disputam a corrida se apoiam ombro a ombro, e o mais forte desloca a
  dupla.
- **Desvio.** Quem corre contorna quem está no caminho, inclusive o árbitro.
- **Fôlego.** O pique cansa, o trote e a parada devolvem, e o desgaste da
  partida não volta. Muda a velocidade, a força nas divididas e a postura: na
  bola parada, quem está ofegante apoia as mãos nos joelhos.
- **Chutes, passes, botes e carrinhos.** O jogo prevê onde a bola vai estar no
  toque; o pé de apoio vai ao lado dela e a chuteira a encontra.
- **Goleiro.** Mergulho, defesa, levantar com a bola, lançamento com a mão e
  chute das mãos refeitos.

### 2.5 Quedas físicas (itens 8.3 e 8.4)

- A queda começa da pose e da velocidade de cada membro no instante do contato
  e segue pela física: força, direção, peso e firmeza de cada um.
- O corpo respeita os limites das juntas, não entra no gramado nem em quem está
  de pé ao lado, e se levanta de onde parou, de bruços ou de costas.

## 3. Finais de campeonato: entrada, taça e premiação

Vale para toda partida que decide um título com troféu, na Carreira, no Modo
Torneio e em cenários. Amistosos e as outras partidas mantêm a entrada
anterior: um teste compara posições e câmeras com as gravadas antes da
mudança.

### 3.1 Entrada em campo

- O troféu da competição fica no centro do gramado, num pedestal redondo com o
  nome e as cores dela. As fitas do troféu têm as cores dos dois finalistas.
- O árbitro entra à frente, no eixo do túnel, e para junto à taça, com os
  assistentes um passo atrás dele. As duas equipes vêm em filas, uma de cada
  lado, com o capitão à frente, e se alinham dos dois lados.
- As duas torcidas recebem os times com sinalizadores, fumaça e papel picado.

### 3.2 Cena da taça

- Dura 5,00 segundos. A câmera gira em torno do troféu, em foco, com reflexos
  no metal, enquanto os dois times andam ao fundo.
- A caminhada é calculada pelo tempo: não para nem recomeça por causa da cena.
  A câmera volta à transmissão num só movimento.

### 3.3 Palco de premiação

O painel plano e enorme deu lugar a um palco na medida das pessoas:
plataforma com degraus, arco iluminado, asas, torres de luz e a arquibancada
visível por dentro e em volta. A ordem dos textos é **CAMPEÕES**, o nome do
campeonato e a fase (**FINAL**, ou a temporada quando o título é de liga).
Nome, fase, cores e troféu vêm da competição da partida. Nomes compridos
diminuem inteiros, sem esticar as letras.

### 3.4 Entrega do troféu

1. No apito, os campeões correm em pares para os braços uns dos outros.
2. Eles sobem e recebem as medalhas, um a um, com o capitão por último.
3. A taça está no pedestal, em destaque.
4. O capitão chega por trás dela, a pega pelas alças, beija, mostra aos dois
   lados e devolve.
5. Com as mãos na base, ele espera com o elenco agachado em volta.
6. Ele a levanta dentro do arco: jatos de faíscas, confete nas cores do
   campeão e o elenco pulando no mesmo compasso.
7. Vêm o plano aéreo com fogos, a volta até a torcida e a foto do time.

Levanta a taça o capitão, se terminou a partida em campo; se não, o próximo na
ordem de capitães do clube e, sem nenhum deles, o jogador de maior avaliação.
Quem foi expulso não sobe ao palco.

### 3.5 Câmeras e controles

- Os três primeiros momentos (apito, alegria e tristeza) escolhem um lado em
  que ninguém fica entre a lente e o assunto. O plano aéreo é calculado pelo
  tamanho real do estádio.
- Entrada: Espaço, Enter, Esc ou clique pula. Cerimônia: Espaço ou clique
  passa ao momento seguinte; Enter ou Esc vai à tela do campeão. Os dois
  funcionam em qualquer instante.

## 4. Bugs corrigidos

### 4.1 Os quatro do documento

1. **Comemoração do gol instantânea.** Agora há um momento de reação, e o
   jogador controla o autor do gol.
2. **Rede presa ao goleiro depois do gol.** A rede ia até 3,1 m com ele; agora
   balança 0,08 a 0,12 m.
3. **Câmera do replay que perdia o lance.** Enquadra a bola, o passe, o
   batedor e o goleiro.
4. **Cartão visto só de lado.** O árbitro o mostra de frente para o jogador e
   para a câmera.

### 4.2 Encontrados durante a etapa, com a medida de antes e depois

| Defeito | Antes | Agora |
| --- | --- | --- |
| alguém na frente da lente no apito final | 14 em 67 finais | 0 em 53 finais |
| campeões que se atravessavam ao correr para o abraço | sim | os outros ficam a pelo menos 0,61 m do par |
| tranco da taça no meio da subida | 4,5 m/s | 3,1 m/s |
| árbitro atravessado por jogadores | 14 vezes por tempo | 1 vez por partida |
| chuteira longe da bola no chute (mediana) | 16 cm | 0,9 cm |
| juntas que saltam mais de 25 cm de um quadro para o outro, em quatro partidas inteiras | 11 | 3 |
| cobrador do lateral colocado na linha de repente | até 1,07 m e 161° | anda até lá |
| quem chegava correndo à zona de uma reposição | perdia 7 m/s num passo | freia com o corpo |
| bola parada arrastada pela grama antes de ser erguida | até 1,3 m | menos de 1 cm |
| goleiro lançando fora de onde estava virado | até 100° | vira antes |
| pés de quem apitava ou gesticulava correndo | até 0,66 m fora do lugar | acompanham a corrida |
| cobrador do escanteio visto de costas | 37% dos quadros | 0% |
| pose de cada um no corte de um replay, comparada à do lance (mediana) | 50 cm | 0,3 cm |
| corpo caído arremessado quando havia gente encostada | até 42 m | afastado a no máximo 0,5 m/s |
| processador gasto por quadro com as poses das 25 pessoas em campo | 1,8 ms | 0,8 ms, com poses idênticas |

### 4.3 Outros

**Finais**

- Árbitro filmado de costas quando recuava ao apitar.
- Figuras que nasciam umas sobre as outras depois de um corte; antebraços
  através do vizinho e do pedestal.
- Rosto do capitão tapado pelo troféu; mãos sempre a 0,2 m da base da taça,
  qualquer que fosse o modelo.
- Medalhas desenhadas escuras; piso do palco estourado no branco; enfeites
  invisíveis em competições de cores claras; boca do túnel vista como uma
  cunha preta; bandeiras da torcida pretas quando vistas de baixo.

**Partida e cenas**

- Expulso que sumia do campo; expulso atravessado por quem estava no caminho.
- Cobrador colocado ao lado da bola no meio da cena de um cartão.
- Ações desenhadas um passo adiantadas quando o relógio estava parado.
- Replay em câmera lenta com as pernas em velocidade normal.
- Paradinha do pênalti em que os cobradores mais rápidos paravam em cima da
  bola.
- Pausa longa demais depois de um gol no fim do tempo.
- Cartão quase preto do lado da sombra; cabelo raspado claro parecendo touca;
  arquibancadas que sumiam em planos distantes; minifaces de goleiros mal
  enquadradas.

**Modos de jogo**

- Resultado de uma partida 3D do torneio perdido ao voltar ao menu.
- Propostas de patrocínio que venciam antes do primeiro dia da temporada.
- Terceira recusa do mesmo clube que nunca encerrava as negociações.

## 5. Testes realizados e resultados

### 5.1 A suíte automática

| Onde | Testes | Verificações | Falhas |
| --- | --- | --- | --- |
| Linux | 480 | 3.558.558 | 0 |
| Windows, pelo Wine | 480 | 3.558.021 | 0 |

O número de verificações muda um pouco de uma vez para outra, porque parte das
partidas dos testes é sorteada. O código publicado foi exportado para uma pasta
vazia, compilado e testado de novo, com o mesmo resultado.

A suíte também rodou inteira com os detectores de erro de memória e de
comportamento indefinido do compilador (AddressSanitizer e
UndefinedBehaviorSanitizer): nenhum aviso no código do jogo. Os três que
apareceram são do redimensionador de imagens que vem com a raylib, em conversões
de ponteiro que não afetam o jogo. Nesse programa, umas dez vezes mais lento, um
teste de tempo (o tecido da rede em até 8 ms por quadro) passou do limite com a
máquina ocupada e ficou dentro dele quando rodou sozinho; no jogo normal são
1,2 ms.

### 5.2 O que o documento pede no item 12

| Pedido | O que foi testado | Arquivos (`tests/`) |
| --- | --- | --- |
| Modo Carreira | criar com um clube do jogo, com um clube copiado e num cenário; avançar o calendário; jogar em 3D e simular; tabela, artilharia e suspensões; notícias, treinos, transferências, patrocínios e coletivas; salvar, carregar e seguir igual; duas temporadas inteiras | `test_career`, `test_career_season`, `test_career_world` |
| Modo Torneio | pontos corridos, mata-mata e grupos + mata-mata em sete combinações de regras; clubes de ligas diferentes e um clube criado; estádio da final; fases até o campeão | `test_tournament`, `test_competitions` |
| Criador de Cenários | criar e importar ligas e copas; transferir, substituir e copiar clubes sem mudar os originais; acesso e rebaixamento; temporada inteira de carreira em dois cenários diferentes | `test_scenario` |
| Animações e gameplay | gols, comemorações controladas, pênaltis, escanteios, cartões, replays, contato, quedas e recuperação, rede do gol | `test_cinematics`, `test_penalty`, `test_set_piece_scenes`, `test_replay`, `test_replay_figures`, `test_contacts`, `test_ragdoll`, `test_strike`, `test_motion`, `test_clash`, `test_goal_net` |
| Cerimônias | entrada, taça, palco, medalhas, capitão, confete e fogos, tela do campeão, competição e clube certos | `test_final_entrance`, `test_title`, `test_title_ceremony`, `test_trophy_delivery`, `test_podium`, `test_finals_everywhere` |
| Geral | salvamentos antigos convertidos, partida comum igual à de antes, erros de memória, custo por quadro | `test_storage`, `test_career_season`, `test_final_entrance` e os itens 5.1 e 5.6 |

Além da suíte, a turnê de capturas joga uma partida e uma final no jogo de
verdade, com o mesmo `.exe` do pacote. As fotos foram conferidas, e o registro
não tem erros; o único aviso é o de que a máquina de testes não tem som.

### 5.3 Finais

| Medida | Resultado |
| --- | --- |
| cena da taça | 5,00 s |
| menor distância entre duas pessoas na entrada | 0,74 m |
| menor distância ao eixo do pedestal na entrada | 2,35 m |
| corpos sobrepostos na entrega | no máximo 2,9 cm (antebraços de vizinhos) |
| mãos do capitão até o lugar delas na taça | até 1,6 cm; 3,9 cm com ela erguida |
| 30, 60 e 144 quadros por segundo | a cerimônia dura 86,1, 85,9 e 85,8 s |
| competições | 8 (as 7 do jogo e uma criada); o palco mostra o nome, a fase, as cores e o troféu de cada uma |
| do apito à tristeza dos vencidos, em 53 finais | ninguém na lente, assunto sempre à vista, árbitro nunca de costas |
| estádios | 12 combinações de tamanho, distância e cobertura |
| palco | 8.130 triângulos; carregamento 0,27 a 0,39 s maior, só em partidas com cerimônia |

### 5.4 Movimento, contato e quedas

| Medida | Resultado |
| --- | --- |
| passada comparada às pessoas capturadas, em 120 medidas | diferença mediana de meio desvio padrão; 2 medidas acima de dois |
| pé apoiado | escorrega no máximo 4 cm/s; as pegadas somam a distância que o corpo andou |
| chutes | 165, com a chuteira a até 0,9 cm da bola na metade e 3,4 cm em 90% |
| contatos por partida, em 160 partidas | 172 sentidos, 3,9 faltas e 3,3 quedas; perto da metade das faltas derruba |
| ombro a ombro | os dois se inclinam 5,6°, e o mais pesado desloca o outro |
| fôlego | 5 s de pique o levam a 67%; 8 s andando o devolvem a 86%, e 20 s parado, a 98%; no fim da partida restam 70% |
| quedas | 96 em 32 partidas, e todos se levantaram; o corpo nunca mais de 0,7 cm dentro do gramado |
| goleiro no mergulho | mãos na bola em todos os quadros |

### 5.5 Câmeras e replays

| Medida | Resultado |
| --- | --- |
| 60 cenas de cartão | a tomada mais curta dura 1,2 s |
| replay da falta | vítima inteira na tela em 100% dos quadros das três câmeras |
| expulsão em 16 pontos do campo | o expulso na tela em 100% dos quadros, da reação dele até o fim da cena |
| lateral e falta | cobrador inteiro em 100%, coberto em 1,7% |
| 43 escanteios | cobrador e bola na tela em 100%, nunca de costas |
| abraço do gol | os dois inteiros em todos os quadros |
| cortes de replay | 95% das figuras a até 4 cm da pose do lance |

### 5.6 Equilíbrio e desempenho

- Em 160 partidas entre computadores, com tempos de 5 minutos: 0,90 ± 0,07
  gol, 10,8 chutes, 285 passes com 78% de acerto, 3,9 faltas e 1,4 cartão por
  partida. São os números de antes das mudanças de movimento, dentro da margem.
- Custo no processador por quadro, com 25 pessoas em campo, num núcleo da
  máquina de testes: 0,8 ms para as poses de todos e 0,12 ms para a partida. É
  o que custavam antes das mudanças de movimento. Na versão 0.3.1 as poses
  levavam 1,8 ms, porque o corpo inteiro de cada um era conferido contra a
  grama, e os braços contra o tronco, ponto por ponto. Agora só se olham os
  pedaços que podem encostar, e 4,3 milhões de poses de seis partidas ficaram
  idênticas às de antes. A 60 quadros por segundo há 16,7 ms por quadro.
- O desempenho em quadros por segundo num computador com placa de vídeo **não
  foi medido**: a máquina de testes não tem uma. `F3` mostra o tempo de quadro
  durante a partida.

## 6. Funcionalidades parcialmente implementadas

- **Animações licenciadas (8.1).** Andar, trotar e correr vêm de pessoas
  capturadas. Chutes, passes, defesas, cabeçadas, comemorações e quedas são
  calculados pelo jogo, a partir de onde a bola e as outras pessoas estão.
  Falta uma captura desses movimentos com licença que permita usá-la e
  redistribuí-la num projeto público; a seção 10 diz o que foi procurado.
- **Expressões do rosto (7.1).** São sete, ligadas ao que a pessoa faz. Não há
  fala nem músculos individuais.
- **Roupa puxada.** Quem agarra ou beija a camisa põe a mão no lugar certo,
  mas o pano não estica.
- **Prorrogação e disputa de pênaltis.** São simuladas: num empate de
  mata-mata, o jogador é avisado e vê o resultado, mas não joga em 3D.
- **Som das cerimônias.** A torcida reage; os fogos de artifício não têm som
  próprio.

## 7. Limitações técnicas

**Finais**

- Nas apresentações curta e normal (10 e 18 s), com as Cenas estendidas
  desligadas, dois ou três jogadores já estão parando no fim da cena da taça.
- Quando o capitão mostra a taça ao lado oposto à câmera, o rosto dele vira
  por um instante (12 a 15% dessa tomada).
- O palco projeta só uma sombra suave no gramado; arco, torres, pedestal e
  troféu projetam sombra de verdade.
- Num abraço entre alguém muito alto e alguém muito baixo, braço e corpo se
  sobrepõem em até 4 cm.

**Movimento e contato**

- As capturas são de corrida em esteira, só para a frente e até 4,7 m/s. O
  pique, a corrida de lado e a de costas são estimados a partir delas.
- Uma junta ainda pode dar um salto visível quando alguém é atingido, gira
  muito rápido ou desliza num carrinho: 44 vezes acima de 18 cm em quatro
  partidas inteiras.
- A partida deixa chutar uma bola a até 1,05 m do corpo; nesses casos, ou com
  um desvio no último instante, a chuteira pode passar a centímetros dela.
- As quedas são calculadas no desenho: a partida decide quem cai e onde fica,
  e a física, como o corpo cai. As pessoas em volta contam como cilindros de
  pé, e um corredor pode passar em parte por cima de quem está deitado.
- No confronto antes do vermelho, dedos entram alguns centímetros na camisa do
  outro por um instante, e em 5 a 6% dos quadros alguém passa na frente.

**Rostos e corpos**

- São gerados a partir dos dados do jogo, não retratos, e não envelhecem com
  as temporadas.
- O peso usado na física é uma estimativa interna do jogo, nunca mostrada.
- A torcida usa modelos mais simples.

**Modos de jogo**

- Não há rebaixamento nas ligas originais, porque os dados não têm segunda
  divisão. Cenários têm.
- As copas nacionais e a internacional são formatos do RSF27, não competições
  oficiais. Troféus, patrocinadores e jornalistas são genéricos ou fictícios.
- Atributos, valores e salários são estimativas do jogo.
- Nas partidas normais não há técnicos nem reservas no banco.

**Ambiente de teste**

- O `.exe` foi testado no Wine, não num Windows de verdade com placa de vídeo.
- A máquina de testes não tem saída de som. Quando cada som toca, e a ausência
  de melodia nos da torcida, os testes conferem; ninguém os ouviu nesta etapa.
- A versão para navegador, prevista para o futuro, não foi compilada nesta
  etapa.

## 8. Pendências para a próxima etapa

1. Medir os quadros por segundo num computador com placa de vídeo e ajustar as
   qualidades gráficas, se preciso.
2. Prorrogação e disputa de pênaltis jogáveis em 3D.
3. Capturas de chutes, dribles, cabeçadas e defesas com licença aberta, ou
   gravadas para o projeto. A ferramenta `tools/motion` já converte passadas
   para o esqueleto do jogo e teria de ser ampliada para golpes isolados.
4. Técnicos e reservas no banco nas partidas normais.
5. Som próprio dos fogos e da entrega do troféu.
6. Mais expressões de rosto, e rostos que envelhecem na carreira.
7. Segunda divisão nos dados originais, para haver rebaixamento sem cenário.
8. Carreiras de seleções, que o documento deixou para depois.

## 9. Arquivos criados e modificados

Desde o começo do trabalho no documento oficial da Etapa 3: 118 arquivos
criados, 123 modificados e 2 apagados, sem contar o pacote do Windows.

### 9.1 Criados

| Pasta | Arquivos |
| --- | --- |
| `src/competitions` | `Competition` |
| `src/career` | `CareerData`, `CareerMatch`, `Season`, `World`, `Universe`, `Market`, `Training`, `Sponsors`, `Press`, `News`; telas `HubMatchDay`, `HubMarketTab`, `HubNewsTab`, `HubPress` |
| `src/tournament` | `Tournament`; telas do menu, do criador e do torneio |
| `src/scenario` | `Scenario`; telas do menu e do editor |
| `src/celebration` | `ChampionInfo`, `ChampionScreen` |
| `src/match` | `CeremonyMoves`, `Clash`, `MatchClash`, `Hug`, `Traffic` |
| `src/matchday` | `FinalEntrance`, `CeremonyPlaces`, `TitleCeremony`, `TrophyDelivery`, `Huddle`, `ClearShot`, `MatchOutcome` |
| `src/render` | pessoas: `Figure`, `FigureHair`, `FigurePaint`, `FigureParts`; movimento: `Motion`, `Strike`, `Ragdoll`; finais: `Ceremony`, `CeremonyRenderer`, `CeremonyStage`, `PodiumModel`, `TrophyModel`, `MetalParts`, `PrintTools` |
| `src/ui`, `src/core` | `CompetitionViews`, `RulesEditor`; `Parallel` |
| `assets/models` | `figure.bin`, `face_maps.png`, `motion.bin` e as licenças `figure-CC0.txt` e `motion-CC-BY.txt` |
| `tools` | `figure/build_figure.py`, `motion/build_motion.py` |
| `tests` | 20 arquivos de testes e `TestFigure.hpp` |
| `docs` | este relatório |

### 9.2 Modificados

| Pasta | Arquivos |
| --- | --- |
| raiz e `docs` | `CMakeLists.txt`, `README.md`, `THIRD_PARTY_NOTICES.md`, `LEIA-ME-WINDOWS.txt` |
| `src/ai` | `AiCommon`, `KeeperAI`, `OfficialsAI`, `SetPieceAI`, `TeamAI` |
| `src/app` | `App`, `Tour` |
| `src/career` | `Career`, `CareerHubScreen`, `CareerMenuScreen`, `NewCareerScreen`, `HubState` e as abas `HubCentralTab`, `HubDevelopmentTab`, `HubOfficeTab`, `HubSeasonTab` |
| `src/controls`, `src/core`, `src/storage` | `HumanController`; `Paths`, `Version`; `Settings`, `Migrations` |
| `src/customization`, `src/graphics`, `src/menus`, `src/ui` | `PlayerEditorScreen`; `FlagAvatarRenderer`; `MainMenuScreen`, `SettingsScreen`; `Widgets` |
| `src/match` | `Match`, `MatchPlayer`, `MatchRules`, `MatchPrep`, `MatchCeremony`, `MatchTactics`, `MatchEvents`, `MatchAccess`, `BallHold`, `Ceremony`, `Kick`, `PenaltyRun`, `RestartZones`, `Tactics`, `TeamSheetBuilder` |
| `src/matchday` | `Cinematics`, `CameraDirector`, `Replay`, `MatchScreen`, `MatchSession`, `MatchBuilder`, `MatchHud`, `MatchIntro`, `TacticsDialog` |
| `src/quickmatch` | `LineupScreen`, `MatchSetup`, `PreMatchScreen` |
| `src/render` | `PlayerModel`, `Gait`, `MatchScene`, `CrowdRenderer`, `CrowdMood`, `StadiumModel`, `NetCloth`, `GroundShadows`, `Minifaces`, `PreviewStage`, `Quality`, `Shaders`, `Gfx` |
| `tests` | 24 arquivos |

### 9.3 Apagados

`src/career/Fixtures.cpp` e `.hpp`: o calendário simples da carreira deu lugar
ao motor de competições. Carreiras salvas no formato antigo são convertidas ao
abrir.

## 10. Animações licenciadas: o que foi pesquisado

| Base | Licença | Decisão |
| --- | --- | --- |
| [Universidade de Bath, 50 corredores](https://researchdata.bath.ac.uk/1341/) (Carter, Chen, Cazzola, Trewartha e Preatoni, 2024, [doi:10.15125/BATH-01341](https://doi.org/10.15125/BATH-01341)) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) | **usada**: andar e correr de 24 homens, 138 gravações |
| [100STYLE](https://www.ianxmason.com/100style/) (Mason, Starke e Komura, 2022, [Zenodo](https://zenodo.org/record/8127870)) | CC BY 4.0 | **usada**: andar abatido |
| [MakeHuman](https://github.com/makehumancommunity/makehuman) | CC0 nos dados usados | **usada**: malha do corpo e do rosto |
| [ACCAD, Ohio State](https://accad.osu.edu/research/motion-lab/system-data) | CC BY 3.0 | não usada: os trechos de gente parada foram convertidos e examinados, e não serviram; para andar e correr, a de Bath tem mais pessoas e velocidades |
| [Quaternius, Universal Animation Library](https://quaternius.com/packs/universalanimationlibrary.html) | CC0 | não usada: movimento estilizado, de jogo de ação |
| [Bandai Namco Research](https://github.com/BandaiNamcoResearchInc/Bandai-Namco-Research-Motiondataset/blob/master/README.md) | CC BY-NC | não usada: proíbe uso comercial |
| [MoVi](https://www.yorku.ca/research/biomotionlab/?p=531) | uso não comercial | não usada, pelo mesmo motivo |
| [Mixamo](https://community.adobe.com/t5/mixamo-discussions/mixamo-faq-licensing-royalties-ownership-eula-and-tos/td-p/13234775) | própria da Adobe | não usada: os arquivos não podem ser redistribuídos, e o repositório é público |
| CMU e [Cologne Mocap](https://mocap.web.th-koeln.de/about.php) | não confirmada | não usadas: a página com os termos não abriu |
| [Soccer-X](https://arxiv.org/pdf/2411.16216) e [GINGA](https://lavinia-rl.github.io/GINGA/) | nenhuma informada | não usadas: são de futebol, mas sem licença publicada não há autorização |

Nenhum arquivo original de captura está no repositório: só o resultado
compacto (7 KB), com o crédito, a licença e o que foi mudado em
`assets/models/motion-CC-BY.txt`.
