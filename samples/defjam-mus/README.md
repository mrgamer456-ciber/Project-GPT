# Envio de arquivos Def Jam .MUS

Coloque aqui os arquivos de áudio extraídos do Def Jam: Fight for NY, por exemplo:

- `main.mus`
- `main(1).mus`
- `loading0.mus`

## Como enviar pelo celular

1. Abra esta pasta no GitHub: https://github.com/mrgamer456-ciber/Project-GPT/tree/main/samples/defjam-mus
2. Toque em **Add file** → **Upload files**.
3. Selecione o arquivo .MUS no celular e confirme em **Commit changes**.
4. O GitHub Actions inicia uma análise automaticamente.

O workflow tenta decodificar com o vgmstream. Se não reconhecer o formato EA R1 usado pelo jogo, ele guarda um relatório com cabeçalho HEX, strings e log do decodificador para investigarmos o formato. A conversão para MP3 só será possível depois de obter áudio PCM/WAV válido.
