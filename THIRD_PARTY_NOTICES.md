# Avisos de terceiros — REALISTIC SANDBOX FOOTBALL 27

O RSF27 usa as bibliotecas, fontes e fontes de dados abaixo. Os textos de
licença completos acompanham o jogo.

## raylib 5.5 — licença zlib/libpng

Copyright (c) 2013-2024 Ramon Santamaria (@raysan5)

This software is provided "as-is", without any express or implied warranty. In no event
will the authors be held liable for any damages arising from the use of this software.

Permission is granted to anyone to use this software for any purpose, including commercial
applications, and to alter it and redistribute it freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not claim that you
   wrote the original software. If you use this software in a product, an acknowledgment
   in the product documentation would be appreciated but is not required.
2. Altered source versions must be plainly marked as such, and must not be misrepresented
   as being the original software.
3. This notice may not be removed or altered from any source distribution.

A raylib inclui GLFW (zlib), miniaudio (domínio público / MIT-0), stb_image,
stb_vorbis e stb_truetype (domínio público / MIT), dr_wav, dr_mp3 e dr_flac
(domínio público / MIT-0).

## nlohmann/json 3.x — licença MIT

Copyright (c) 2013-2022 Niels Lohmann. Texto completo em
`third_party/nlohmann/LICENSE.MIT` (no código-fonte).

## Fontes Barlow e Barlow Condensed — SIL Open Font License 1.1

Copyright 2017 The Barlow Project Authors (https://github.com/jpt/barlow).
Texto completo da licença em `assets/fonts/OFL-Barlow.txt`.

## Textura do gramado — ambientCG "Grass 005", CC0 1.0 Universal

O detalhe do gramado (`assets/textures/grass_detail.jpg`) foi gerado a partir do
material "Grass 005" do ambientCG (https://ambientcg.com/a/Grass005), distribuído
sob a licença Creative Commons CC0 1.0 Universal
(https://creativecommons.org/publicdomain/zero/1.0/): uso, modificação e
redistribuição permitidos, inclusive comercialmente, sem exigência de crédito.
Created using Grass 005 from ambientCG.com, licensed under the Creative Commons
CC0 1.0 Universal License. A imagem foi processada pelo RSF27 (brilho, tom e
altura das folhas, sem as variações maiores que alguns centímetros) com
`tools/textures/make_grass_detail.py`; as cores, as faixas de corte e as linhas
do campo são do próprio jogo.

## Corpo humano — MakeHuman, CC0 1.0 Universal

O corpo dos jogadores (`assets/models/figure.bin` e `face_maps.png`) foi feito a
partir da malha base, das variações de forma e dos pesos do esqueleto do projeto
MakeHuman (https://github.com/makehumancommunity/makehuman), liberados como
Creative Commons CC0 1.0 Universal. Origem e o que foi mudado:
`assets/models/figure-CC0.txt`.

## Movimentos capturados de pessoas reais — CC BY 4.0

O jeito de andar e de correr (`assets/models/motion.bin` e as tabelas da passada em
`src/render/Gait.cpp`) vem de duas capturas de movimento publicadas com a licença
Creative Commons Atribuição 4.0 Internacional
(https://creativecommons.org/licenses/by/4.0/):

- Carter, J., Chen, X., Cazzola, D., Trewartha, G., Preatoni, E., 2024. *Full Body
  Kinematics and Ground Reaction Forces of Fifty Heterogeneous Runners Completing
  Treadmill Running at Various Speeds and Gradients*. Bath: University of Bath
  Research Data Archive. https://doi.org/10.15125/BATH-01341
- Mason, I., Starke, S., Komura, T., 2022. *100STYLE Dataset* (do artigo
  https://doi.org/10.1145/3522618). https://doi.org/10.5281/zenodo.8127870

Os dados foram mudados: o jogo só leva passadas médias, convertidas para o boneco
do jogo por `tools/motion/build_motion.py`; nenhum arquivo original o acompanha. Os
detalhes estão em `assets/models/motion-CC-BY.txt`. Os autores não têm ligação com o
RSF27 nem o endossam.

## Dados do universo 2026/27

Os fatos dos clubes e jogadores (participantes das ligas, elencos, números,
nacionalidades, datas de nascimento, alturas, posições, estádios e técnicos)
foram reunidos a partir de artigos públicos da Wikipédia em inglês, consultados
em 07/12/2026. As avaliações, atributos, potenciais, finanças e calendários de
carreira são **estimativas próprias do RSF27** — não são dados oficiais de
nenhuma liga, clube ou outro jogo.

Escudos, uniformes e bandeiras exibidos por padrão são desenhos provisórios
gerados pelo próprio jogo; nenhum logotipo oficial é distribuído. O jogador pode
importar suas próprias imagens na Personalização.

O RSF27 não tem relação com FIFA, EA Sports, ligas ou clubes citados.
