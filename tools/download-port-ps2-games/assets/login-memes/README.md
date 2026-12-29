# Memes aleatórios do login

Esta pasta fica reservada para o efeito exibido após uma tentativa de login de administrador malsucedida.

## Estrutura dos arquivos

- `images/meme-01.jpg` até `images/meme-06.jpg` — imagens dos memes.
- `audio/meme-01.mp3` até `audio/meme-06.mp3` — áudio correspondente a cada imagem.
- `manifest.json` — configuração das combinações e probabilidades.

## Regras planejadas

- 6 combinações de imagem + áudio.
- Cada combinação começa com 1/6 de chance (aproximadamente 16,67%).
- O áudio correspondente toca em loop por até 40 segundos, respeitando a política de reprodução do navegador.
- Exibir controle para silenciar/parar o som; volume inicial moderado.
- O efeito só será integrado à página depois de revisar o fluxo de autenticação, sem alterar as permissões do administrador.

Os arquivos de imagem e áudio ainda precisam ser enviados. Esta pasta é apenas a preparação dos caminhos.
