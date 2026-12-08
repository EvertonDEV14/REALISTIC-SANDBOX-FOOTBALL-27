# Etapa 2 — Plano técnico e acompanhamento

Documento de trabalho da Etapa 2 (sistema de partidas). Cada item só é marcado
quando está implementado, integrado e verificado (teste automático, partida
simulada ou captura de tela).

## Decisões técnicas

- **Cena 3D única (raylib, OpenGL 3.3)**: gramado, gols, rede, estádio e torcida
  ficam no mesmo mundo 3D (metros, origem no centro do campo, X = comprimento,
  Z = largura, Y = altura). Assim gols/rede/estádio e jogadores têm a mesma
  câmera, profundidade e iluminação (sem "colagem" 2D sobre 3D).
- **Jogadores 2.5D**: personagens articulados gerados por código (malhas suaves
  por parte do corpo, esqueleto próprio, animação procedural sincronizada com a
  distância percorrida para os pés não deslizarem), sombreamento em degraus e
  contorno — visual de ilustração 2D em alta resolução, sem pixel art. Cada
  jogador recebe uma textura própria (uniforme, número, rosto, cabelo).
- **Simulação com passo fixo** (60 Hz, bola com subpassos de 240 Hz) separada da
  renderização (interpolação). O motor de partida (`src/match`, `src/ai`,
  `src/physics`) não depende de janela nem de GPU: roda em testes, sem tela,
  partidas inteiras IA x IA.
- **Rede**: tecido massa-mola (Verlet + restrições de distância) com pontos
  fixos nos postes/travessão/suportes; resolução e iterações por qualidade; a
  rede dorme quando parada (custo zero).
- **Sombras**: projeção planar exata sobre o gramado (campo plano) — uma por
  refletor; no Ultra, suavizadas por desfoque em textura intermediária.
- **Torcida**: milhares de torcedores em poucos desenhos (malha única por setor),
  animados no shader com fase/atraso individuais e excitação por setor.
- **Áudio**: efeitos e ambiente de estádio sintetizados pelo próprio jogo (sem
  gravações protegidas); todos substituíveis por arquivos importados.
- **IA facial**: interface independente de provedor. Provedores: "Nenhum"
  (padrão, informa que não há IA conectada) e "Comando local" (executa um
  programa/modelo configurado pelo usuário com {entrada} e {saida}). O jogo não
  inclui modelo de IA; nada é simulado.
- **Aparência padrão dos jogadores**: gerada de forma determinística a partir do
  ID (não da nacionalidade) e editável no editor.

## Estrutura

```
src/match/         motor: tipos, campo, bola, jogadores, partida, regras, eventos, estatísticas, chutes
src/physics/       colisões, rede (tecido)
src/ai/            IA de equipe, jogadores, decisões com bola, goleiros, árbitro, bolas paradas
src/render/        shaders, gramado, gols/rede, estádio, torcida, bandeiras, jogadores, bola, sombras, partículas, qualidade
src/presentation/  câmeras, introdução, escalações
src/hud/           placar, radar, painéis, menu de pausa, resumo
src/controls/      mapeamento de comandos e tela de controles
src/audio/         áudio da partida e da torcida (+ síntese)
src/customization/ editores (clubes, uniformes, estádios, jogadores, rosto, cabelo, equipamentos, sons)
```

## Blocos e critérios

### A — Motor de partidas
- [ ] Campo, bola (gravidade, arrasto, efeito Magnus, quique, rolagem, traves)
- [ ] Jogadores (aceleração, curvas, corrida, energia, colisões)
- [ ] Controles teclado+mouse com mapeamento editável
- [ ] Passe curto/longo/profundidade/cruzamento, chutes (colocado, forte, rasteiro, alto) com força por tempo
- [ ] Troca de jogador, desarme, carrinho, ações defensivas contextuais
- [ ] IA de equipe/jogador/goleiro
- [ ] Câmera principal

### B — Regras
- [ ] Gol (autor/assistência), lateral, escanteio, tiro de meta, falta, tiro livre (barreira), pênalti, impedimento
- [ ] Cartões, árbitro, relógio, acréscimos, intervalo, fim de jogo

### C — Estádios e gráficos
- [ ] Estádios 3D procedurais (variações), gols 3D, rede deformável
- [ ] Jogadores aprimorados, iluminação, sombras, 5 qualidades + automática, resolução/escala independentes

### D — Torcida e apresentação
- [ ] Torcida dinâmica com cores dos clubes, bandeiras, faixas, reações, áudio
- [ ] Introdução (classificação da partida, entrada dos times, escalações), câmera de pênalti

### E — Personalização
- [ ] Clubes (criar/editar/escudo/cores/uniformes/estádio/bandeiras/faixas/sons/torcida)
- [ ] Estádios a partir de modelos-base + importação GLB/GLTF/OBJ
- [ ] Jogadores (criar/editar, atributos, aparência), rosto (manual, PNG, IA), cabelo (pintura em camadas), minifaces
- [ ] Bolas e chuteiras (cores, texturas, modelos), sons e músicas

### F — Integração e otimização
- [ ] Partida Rápida → partida → resumo; diagnóstico de desempenho (F3)
- [ ] Testes (física, regras, IA x IA, controles), pacote Windows, relatório
