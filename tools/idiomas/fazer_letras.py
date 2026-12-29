#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Desenha as letras que faltam no jogo para um pacote de idioma.

Uso:
    python tools/idiomas/fazer_letras.py <pasta do pacote> --latina NotoSans-CondensedSemiBold.ttf [--ideogramas NotoSansJP-Bold.otf]

Le textos.tsv e grava, na mesma pasta, letras.bin (formato em mods-padrao/README.md)
e LICENCA-LETRAS.txt. Origem e licenca das fontes: third_party/fonts/noto/README.md.
Nenhum desenho do jogo entra no arquivo: as letras acentuadas do portugues, do
espanhol e do frances saem da letra do disco do jogador, e daqui vai so o acento.

Precisa de Pillow e numpy.
"""

from __future__ import annotations

import argparse
import collections
import hashlib
import pathlib
import re
import struct
import unicodedata

import numpy as np
from PIL import Image, ImageDraw, ImageFont

W, H = 16, 32  # texels de uma letra
FINE = 8  # o desenho e feito maior e depois reduzido
BASELINE = 26  # a linha de baixo das letras do jogo
CAP = 20  # altura das maiusculas do jogo
LIGHT = 14  # nivel do miolo; 1 e o contorno preto e 0 e transparente
CAPITAL_MARK = 0x80000000

# O que o disco ja tem (o mesmo que discCell em native/game_text.cpp).
ON_DISC = set("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 \u00a0\u3000"
              "'\u2018\u2019\u00b7\u30fb\u2026\u2013\u2014.,:!?\u3002\u3001+-\u00d7\u00f7=\"\u201c\u201d()%&$/*#@")
# Acento -> (sinal solto na fonte, posicao). O programa poe o acento sobre a letra do disco.
MARKS = {0x300: "\u0060", 0x301: "\u00b4", 0x302: "\u02c6", 0x303: "\u02dc", 0x308: "\u00a8", 0x327: "\u00b8"}
ROTATED = set("\u00bf\u00a1")  # o programa vira o ? e o ! do disco


def on_disc(letter: str) -> bool:
    code = ord(letter)
    return letter in ON_DISC or (0xFF01 <= code <= 0xFF5E and chr(code - 0xFEE0) in ON_DISC)


def letters_of(texts: pathlib.Path) -> collections.Counter[str]:
    used: collections.Counter[str] = collections.Counter()
    for line in texts.read_text(encoding="utf-8-sig").splitlines():
        fields = line.split("\t", 2)
        if line.startswith("#") or len(fields) < 3:
            continue
        used.update(re.sub(r"\{[0-9a-fA-F]*\}|\\[n\\]", "", fields[2]))
    return used


def ink(font: ImageFont.FreeTypeFont, letter: str) -> tuple[np.ndarray, float]:
    """O desenho da letra, recortado, e a linha de base contada do alto dele."""
    x0, y0, x1, y1 = font.getbbox(letter, anchor="ls")
    image = Image.new("L", (max(1, x1 - x0), max(1, y1 - y0)), 0)
    ImageDraw.Draw(image).text((-x0, -y0), letter, font=font, fill=255, anchor="ls")
    return np.asarray(image), -y0


def outlined(drawing: Image.Image, wide: int) -> np.ndarray:
    """Reduz para 16x32 e poe o contorno preto de um texel; `wide` = pontos por texel na horizontal."""
    big = np.asarray(drawing, dtype=np.float32) / 255
    # Contorno: tudo a ate um texel da tela (e nao da textura) da letra.
    grown = big.copy()
    reach = FINE
    ys, xs = np.mgrid[-reach:reach + 1, -reach:reach + 1]
    for dy, dx in zip(*(a[(ys**2 + xs**2) <= reach**2] for a in (ys, xs))):
        if dy % 2 or dx % 2:
            continue
        grown = np.maximum(grown, np.roll(big, (dy, dx), (0, 1)))
    def small(a: np.ndarray) -> np.ndarray:
        return a.reshape(H, FINE, W, wide).mean(axis=(1, 3))
    light, shade = small(big), small(grown)
    return np.where(light > 0.08, 1 + np.rint((LIGHT - 1) * np.minimum(1, light * 1.1)), np.where(shade > 0.45, 1, 0)).astype(np.uint8)


def place(image: np.ndarray, top: float, height: float, most: float = 14.0) -> np.ndarray:
    """A letra no meio da celula, do texel `top` com `height` de altura, com no maximo `most` de largura."""
    wide = min(image.shape[1] / FINE, most)
    resized = Image.fromarray(image).resize((max(1, round(wide * FINE)), max(1, round(height * FINE))), Image.LANCZOS)
    canvas = Image.new("L", (W * FINE, H * FINE), 0)
    canvas.paste(resized, (round((W - wide) * FINE / 2), round(top * FINE)))
    return outlined(canvas, FINE)


def narrow(font: ImageFont.FreeTypeFont, letter: str) -> np.ndarray:
    """Letra de meia largura, na linha de base do jogo; o que sobra acima ou abaixo da celula e encolhido."""
    image, above = ink(font, letter)
    above, below = above / FINE, image.shape[0] / FINE - above / FINE
    top = max(1.5, BASELINE - above)
    split = max(0, min(image.shape[0], round(above * FINE)))
    if below <= 4.5 or split == 0:
        return place(image, min(top, H - 1.5 - image.shape[0] / FINE) if split == 0 else top, BASELINE - top + max(0.0, below) if split else image.shape[0] / FINE)
    # Perna longa: so a parte de baixo encolhe.
    leg = Image.fromarray(image[split:]).resize((image.shape[1], round(4.5 * FINE)), Image.LANCZOS)
    body = Image.fromarray(image[:split]).resize((image.shape[1], round((BASELINE - top) * FINE)), Image.LANCZOS)
    whole = np.concatenate([np.asarray(body), np.asarray(leg)])
    return place(whole, top, whole.shape[0] / FINE)


def wide(font: ImageFont.FreeTypeFont, letter: str) -> np.ndarray:
    """Ideograma ou kana: um quadro de 32x32 pontos da tela em 16x32 texels."""
    size = font.size / FINE
    canvas = Image.new("L", (32 * FINE, H * FINE), 0)
    left, top = (32 - size) / 2, (H - size) / 2 - 0.5
    ImageDraw.Draw(canvas).text((left * FINE, (top + 0.88 * size) * FINE), letter, font=font, fill=255, anchor="ls")
    return outlined(canvas, 2 * FINE)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("pacote", type=pathlib.Path)
    parser.add_argument("--latina", type=pathlib.Path, required=True, help="fonte das letras latinas e cirilicas")
    parser.add_argument("--ideogramas", type=pathlib.Path, help="fonte do japones ou do chines")
    args = parser.parse_args()

    used = letters_of(args.pacote / "textos.tsv")
    latin = ImageFont.truetype(str(args.latina), 100)
    x0, y0, x1, y1 = latin.getbbox("H", anchor="ls")
    latin = ImageFont.truetype(str(args.latina), round(100 * CAP * FINE / -y0))
    ideograms = ImageFont.truetype(str(args.ideogramas), 27 * FINE) if args.ideogramas else None

    shapes: dict[int, np.ndarray] = {}
    missing = []
    blank = {id(f): ink(f, "\U0010fffd")[0] for f in (latin, ideograms) if f}  # o quadro de letra que nao existe
    for letter in sorted(used):
        if on_disc(letter) or letter in ROTATED:
            continue
        parts = unicodedata.normalize("NFD", letter)
        if len(parts) == 2 and parts[0].isascii() and ord(parts[1]) in MARKS:
            capital = parts[0].isupper()
            mark = ord(parts[1])
            image, _ = ink(latin, MARKS[mark])
            rows = np.flatnonzero(image.max(axis=1) > 60)  # so o acento, sem o vazio ate a linha de base
            image = image[rows[0]:rows[-1] + 1]
            tall = image.shape[0] / FINE
            if mark == 0x327:
                shape = place(image, 25.5, min(tall, 4.5))
            elif capital:
                height = min(tall, 4.5)
                shape = place(image, 6.0 - height, height, 10)
            else:
                height = min(tall, 5.0)
                shape = place(image, 11.0 - height, height, 10)
            shapes[mark | (CAPITAL_MARK if capital else 0)] = shape
            continue
        font = ideograms if unicodedata.east_asian_width(letter) in "WF" else latin
        if font is None or np.array_equal(ink(font, letter)[0], blank[id(font)]):
            missing.append(letter)
            continue
        shapes[ord(letter)] = wide(font, letter) if font is ideograms else narrow(font, letter)
    if missing:
        print("sem desenho nas fontes dadas: " + " ".join(f"U+{ord(c):04X}" for c in missing))
        return 1

    out = bytearray(b"IBLETRAS" + struct.pack("<I", len(shapes)))
    for code, shape in sorted(shapes.items()):
        flat = shape.ravel()
        out += struct.pack("<I", code) + (flat[0::2] | flat[1::2] << 4).tobytes()
    (args.pacote / "letras.bin").write_bytes(out)

    licences = pathlib.Path(__file__).resolve().parents[2] / "third_party" / "fonts" / "noto"
    notes = ["As letras de letras.bin foram desenhadas a partir das fontes abaixo e seguem a mesma licenca, a SIL Open Font", "License 1.1.", ""]
    texts = []
    for path, licence in ((args.latina, "OFL-NotoSans.txt"), (args.ideogramas, "OFL-NotoSansCJK.txt")):
        if path:
            notes.append(f"- {path.name}, SHA-256 {hashlib.sha256(path.read_bytes()).hexdigest()}")
            texts.append((licences / licence).read_text(encoding="utf-8"))
    (args.pacote / "LICENCA-LETRAS.txt").write_text("\n".join(notes) + "\n\n" + "\n\n".join(texts), encoding="utf-8", newline="\n")
    print(f"{len(used)} letras diferentes nos textos, {len(shapes)} desenhos em letras.bin")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
