#!/usr/bin/env python3
"""Gera as texturas do Backrooms (BMP 24 bits, 128x128, tileaveis) em DATA/Textures.
Sem dependencias externas. Uso: python3 tools/gen_textures.py"""
import os, random, struct, math

S = 128
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "DATA", "Textures")
os.makedirs(OUT, exist_ok=True)
random.seed(1337)

def clamp(v): return max(0, min(255, int(v)))

def save_bmp(name, px):
    rowpad = (4 - (S * 3) % 4) % 4
    data = bytearray()
    for y in range(S - 1, -1, -1):               # BMP e de baixo pra cima
        for x in range(S):
            r, g, b = px[y][x]
            data += bytes((clamp(b), clamp(g), clamp(r)))
        data += b"\0" * rowpad
    hdr = b"BM" + struct.pack("<IHHI", 54 + len(data), 0, 0, 54)
    dib = struct.pack("<IiiHHIIiiII", 40, S, S, 1, 24, 0, len(data), 2835, 2835, 0, 0)
    with open(os.path.join(OUT, name), "wb") as f:
        f.write(hdr + dib + bytes(data))
    print("ok", name)

def blank(c): return [[c for _ in range(S)] for _ in range(S)]

# ---------- papel de parede amarelo (parede) ----------
def wall():
    px = blank((0, 0, 0))
    for y in range(S):
        for x in range(S):
            r, g, b = 205, 183, 92
            stripe = (x // 8) % 2                   # listras verticais (periodo 16 divide 128)
            if stripe: r, g, b = r - 14, g - 14, b - 10
            if x % 16 in (0, 15): r, g, b = r - 22, g - 22, b - 14      # filete entre listras
            # losangos pequenos de padrao
            if (x % 16 == 8) and (y % 16 in (4, 12)): r, g, b = r - 25, g - 25, b - 16
            n = random.randint(-9, 9)               # ruido (tileavel por ser por-pixel)
            # leve sujeira / umidade perto do rodape
            if y > 90: k = (y - 90) / 38.0; r -= 40 * k; g -= 42 * k; b -= 30 * k
            px[y][x] = (r + n, g + n, b + n)
    for y in range(S - 12, S):                      # rodape marrom
        for x in range(S):
            n = random.randint(-5, 5)
            shade = 0 if y > S - 11 else 35
            px[y][x] = (92 + n + shade, 68 + n + shade, 32 + n + shade // 2)
    return px

# ---------- carpete (chao) ----------
def floor():
    px = blank((0, 0, 0))
    for y in range(S):
        for x in range(S):
            r, g, b = 150, 128, 62
            n = random.randint(-18, 18)             # fibras
            if (x + y) % 4 == 0: n -= 6
            if (x * 7 + y * 13) % 29 == 0: n -= 14  # manchinhas
            px[y][x] = (r + n, g + n, b + n * 0.6)
    return px

# ---------- forro de teto ----------
def ceiling():
    px = blank((0, 0, 0))
    for y in range(S):
        for x in range(S):
            r, g, b = 214, 205, 160
            n = random.randint(-8, 8)
            if random.random() < 0.05: n -= 28      # furinhos do forro acustico
            edge = min(x, y, S - 1 - x, S - 1 - y)
            if edge < 2: r, g, b = r - 55, g - 55, b - 45   # borda/perfil da grade
            elif edge < 4: r, g, b = r - 15, g - 15, b - 12
            px[y][x] = (r + n, g + n, b + n)
    return px

# ---------- painel de luz fluorescente ----------
def light():
    px = blank((0, 0, 0))
    for y in range(S):
        for x in range(S):
            edge = min(x, y, S - 1 - x, S - 1 - y)
            if edge < 5:       c = (150, 148, 130)          # moldura
            elif edge < 9:     c = (225, 225, 205)
            else:
                # difusor com 3 lampadas
                lamp = min(abs(y - 36), abs(y - 64), abs(y - 92))
                glow = 255 - min(lamp, 12) * 2.5
                c = (glow, glow, glow - 14)
            n = random.randint(-3, 3)
            px[y][x] = (c[0] + n, c[1] + n, c[2] + n)
    return px

save_bmp("wall_paper.bmp", wall())
save_bmp("floor_carpet.bmp", floor())
save_bmp("ceiling_tile.bmp", ceiling())
save_bmp("ceiling_light.bmp", light())
