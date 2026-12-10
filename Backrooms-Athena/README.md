# Backrooms PS2 — AthenaEnv

Projeto de exploração em primeira pessoa para PS2, feito em JavaScript com AthenaEnv.

## Estrutura necessária

O arquivo `main.js` carrega os recursos externamente. A pasta `DATA` deve ficar ao lado de `main.js`, sem ser embutida no ELF:

```
Backrooms-Athena/
  main.js
  DATA/
    Menu/
      menu_bg.bmp
      Main.wav
    Player/
      hand/
        linternOff.bmp
        linternOn.bmp
    Texturas/
      wall_paper.bmp
      floor_carpet.bmp
      ceiling_tile.bmp
      ceiling_light.bmp
```

Use os arquivos da pasta `Backrooms-extracted/Backrooms/DATA` já existente no repositório para montar essa estrutura no dispositivo.

## Controles atuais

- Analógico esquerdo: andar e strafe
- Analógico direito: olhar
- L1: ligar/desligar lanterna
- R1: correr (consome stamina)
- L3: agachar
- X: pular

## O que já está no código

- Menu, opções de música e créditos
- Labirinto procedural conectado com várias salas, passagens e paredes
- Texturas de parede, carpete, teto e luminárias
- Câmera em primeira pessoa e colisão básica nas paredes/portas
- Lanterna com troca das imagens da mão e mudança na iluminação
- Corrida, stamina, agachamento e salto

O código ainda precisa ser testado no PS2/AthenaEnv real. A geração do labirinto e os recursos gráficos podem precisar de ajustes conforme o resultado no console.
