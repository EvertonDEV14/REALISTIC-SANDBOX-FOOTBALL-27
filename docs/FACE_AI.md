# Rostos com IA — como conectar um provedor

O editor de jogadores tem três modos de rosto: **Gerado** (desenhado pelo jogo
a partir dos controles do editor), **Foto** (imagem PNG/JPG importada, com
escala, posição, proporção e opacidade) e **IA**.

O jogo **não inclui nenhum modelo de IA** e não se conecta sozinho a nenhum
serviço on-line. O modo IA só gera rostos por meio de um provedor configurado
por você. Sem configuração, o editor mostra "Nenhum provedor de IA
configurado" e o botão de gerar fica desativado.

## Provedor por programa externo

Crie o arquivo `saves/face_ai.json` (na pasta de dados do jogo):

```json
{
  "provider": "command",
  "name": "Meu gerador",
  "command": "C:/ferramentas/gerar_rosto.exe",
  "timeoutSeconds": 180
}
```

- `command`: caminho completo do programa. Ele é executado diretamente, sem
  passar por um terminal (os argumentos não são interpretados por shell).
- `timeoutSeconds`: tempo máximo (5 a 3600 s). Depois disso o programa é
  encerrado e o editor informa a falha.

Ao clicar em **Gerar rosto**, o jogo grava `saves/tmp/face_ai/request.json`
e executa o programa com o caminho desse arquivo como único argumento:

```json
{
  "schemaVersion": 1,
  "prompt": "zagueiro de barba curta e cabelo raspado",
  "reference": "",
  "size": 512,
  "output": "C:/.../saves/tmp/face_ai/rosto.png"
}
```

O programa deve gravar uma imagem PNG (de preferência quadrada, com o rosto
centralizado e de frente) no caminho de `output` e terminar com código 0.
Qualquer outro código, a ausência da imagem ou uma imagem inválida é mostrada
como erro no editor. A imagem aceita é copiada para a biblioteca de mídia
(`saves/media/photos/`) e passa a ser usada como foto do rosto, com os mesmos
ajustes de enquadramento do modo Foto.

O programa pode usar qualquer serviço ou modelo (local ou on-line): essa
escolha, e o cumprimento dos termos de uso desse serviço, é de quem o
configura. Use apenas imagens que você tem direito de usar.

## Limitações atuais

- Um pedido por vez; ele pode ser cancelado no editor.
- Não disponível na versão para navegador (que não executa programas).
- `reference` só recebe o caminho da foto importada do jogador quando você
  marca "Usar a foto importada como referência" no editor; caso contrário
  fica vazio. O jogo apenas informa o caminho ao programa configurado.
