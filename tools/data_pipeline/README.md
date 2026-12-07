# Pipeline de dados (REALISTIC SANDBOX FOOTBALL 27)

Scripts Python (somente biblioteca padrão) que geram a pasta `data/` do jogo a
partir de fatos públicos da Wikipédia em inglês.

| Arquivo | Função |
| --- | --- |
| `wiki.py` | Download em lote via `Special:Export` com cache local e parsing de wikitexto (infobox, seções, predefinições). |
| `clubs_config.py` | Ligas da temporada (participantes verificados, promovidos, rebaixados) e os 60 clubes com estádio e capacidade. |
| `countries.py` | Países (código FIFA, nome em português, apelidos) e a descrição vetorial das bandeiras. |
| `squads.py` | Leitura do elenco principal (`{{Fs start}}`) e dos dados básicos dos artigos dos jogadores. |
| `rating_model.py` | **Fonte única** do modelo de avaliação: atributos, estatísticas de face, pesos por posição e faixas. Exportado para `data/rules/rating_model.json` e lido pelo jogo. |
| `kits_config.py` | Uniformes tradicionais (padrão e cores) definidos manualmente. |
| `rating_overrides.py` | Avaliações próprias aproximadas para jogadores conhecidos (estimativas do RSF27, **não** oficiais). |
| `build_data.py` | Gera `data/` (clubes, jogadores, estádios, ligas, países, regras e o universo padrão). |
| `fetch_all.py` | Baixa e guarda em cache os artigos necessários. |

## Regenerar os dados

```bash
python3 -I tools/data_pipeline/fetch_all.py --cache /caminho/para/cache --stage all
python3 -I tools/data_pipeline/build_data.py --cache /caminho/para/cache --out data
python3 -I tools/data_pipeline/build_data.py --cache /caminho/para/cache --out data --report
```

O cache pode ficar fora do repositório; ele não é versionado.

## Política de dados

* Nomes, nacionalidades, datas de nascimento, alturas, posições, números,
  estádios e participantes das ligas vêm de artigos públicos (data de acesso
  registrada em cada arquivo, campo `source`).
* Quando um jogador não tem artigo próprio, apenas os dados do elenco são
  usados (sem idade ou altura inventadas).
* As avaliações (atributos e overall) são **estimativas próprias** do
  RSF27, geradas por heurística (destaque público, idade, posição) e ajustes
  manuais. Elas não são copiadas de nenhum outro jogo ou base proprietária.
* Escudos são **provisórios e procedurais** (formas e cores), substituíveis
  por imagens importadas pelo jogador no editor de personalização.
