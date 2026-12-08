# REALISTIC SANDBOX FOOTBALL 27

Simulador de futebol 2D em estilo *sandbox*, feito em **C++20** com **raylib**,
**CMake** e dados em **JSON**. O universo inicial traz o **Brasileirão Série A
2026**, a **Premier League 2026/27** e **La Liga 2026/27**, com 60 clubes e cerca
de 1.700 jogadores reais. Todas as avaliações são estimativas próprias do jogo.

> Status: **Etapa 1 — Fundamentos**, em andamento. Prontos: menus,
> configurações, Partida Rápida até o pré-jogo e a base do Modo Carreira. Em
> desenvolvimento: Personalização (editor de clubes/elencos e biblioteca de
> imagens e áudios). A partida em campo chega na Etapa 2.

## Baixar e jogar (Windows)

1. Baixe [`download/RSF27-Windows-x64.zip`](download/RSF27-Windows-x64.zip)
   (no GitHub, abra o arquivo e clique em **Download raw file**).
2. Extraia o ZIP inteiro em uma pasta.
3. Abra **`REALISTIC SANDBOX FOOTBALL 27.exe`**. Se o SmartScreen avisar que o
   aplicativo não é reconhecido, clique em *Mais informações* → *Executar assim
   mesmo* (o executável não tem assinatura digital).

Requisitos: Windows 10/11 64 bits e vídeo com OpenGL 3.3. Instruções completas
no arquivo `LEIA-ME.txt` dentro do pacote.

## Controles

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
  app/            janela, pilha de telas, transições, diálogos, avisos
  graphics/       fontes, texto, ícones, fundo, escudos, uniformes, bandeiras
  ui/             entrada (teclado/mouse/controle), foco, widgets, visões do jogo
  audio/          efeitos sintetizados, música do menu, prévia de áudio
  menus/          carregamento, menu principal, configurações
  quickmatch/     Partida Rápida (liga, clubes, uniformes, escalação, pré-jogo)
  career/         Modo Carreira (dados, calendário, saves, menu, criação, hub)
  customization/  Personalização e biblioteca de mídia
  imports/        validação, cópia e catálogo de imagens/áudios importados
  leagues/ teams/ players/ storage/ core/   modelo de dados e persistência
data/             universo 2026/27 (ligas, clubes, jogadores, estádios, regras)
assets/           fontes (Barlow, OFL), ícone
config/           configurações padrão
saves/            dados do jogador (criada pelo jogo, fora do Git)
tests/            testes unitários (rsf_tests)
tools/            pipeline de dados (Python) e empacotamento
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
