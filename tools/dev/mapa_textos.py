#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Mapeia as fontes de texto de uma copia extraida de Illbleed (USA).

Uso:
    python tools/dev/mapa_textos.py <pasta_data_files> [--saida-local <arquivo.tsv>] [--resumo <arquivo.json>]

Por politica legal (LEGAL.md), este script NAO contem texto do jogo. A saida
em --resumo traz apenas contagens, enderecos, tamanhos e estatisticas de
codigos. A saida em --saida-local lista enderecos e somas CRC-32 para uso
local e nao deve ser versionada.
"""

from __future__ import annotations

import argparse
import collections
import glob
import hashlib
import json
import os
import struct
import zlib

# Quantidade de bytes de argumento para cada codigo de controle (0x80..0x90).
# Confirmada nas tabelas de desvio em 1ST_READ.BIN (0x8c01f74c e 0x8c01f890).
OPCODE_ARGS = {
    0x80: 0,
    0x81: 0,
    0x82: 0,
    0x83: 1,
    0x84: 0,
    0x85: 2,
    0x86: 2,
    0x87: 4,
    0x88: 1,
    0x89: 1,
    0x8a: 1,
    0x8b: 0,
    0x8c: 0,
    0x8d: 1,
    0x8e: 4,
    0x8f: 0,
    0x90: 0,
}

# Tamanhos de textura PowerVR aceitos no inventario.
VALID_DIMS = {8, 16, 32, 64, 128, 256, 512, 1024}


def crc32_hex(data: bytes) -> str:
    return f"{zlib.crc32(data) & 0xFFFFFFFF:08x}"


def parse_message(buf: bytes, start: int):
    """Le uma mensagem codificada em indices de glifo ate 0x80 ou 0x8b."""
    o = start
    glyphs = 0
    page0 = 0
    page_gt0 = 0
    codes: collections.Counter[int] = collections.Counter()
    arg_vals: dict[int, collections.Counter[tuple[int, ...]]] = collections.defaultdict(
        collections.Counter
    )
    pages: collections.Counter[int] = collections.Counter()
    while o < len(buf):
        x = buf[o]
        o += 1
        if x & 0x80:
            if x not in OPCODE_ARGS:
                return None
            nargs = OPCODE_ARGS[x]
            if o + nargs > len(buf):
                return None
            args = tuple(buf[o : o + nargs])
            codes[x] += 1
            arg_vals[x][args] += 1
            o += nargs
            if x in (0x80, 0x8b):
                return {
                    "start": start,
                    "end": o,
                    "length": o - start,
                    "glyphs": glyphs,
                    "page0": page0,
                    "page_gt0": page_gt0,
                    "codes": codes,
                    "arg_vals": arg_vals,
                    "pages": pages,
                    "raw": buf[start:o],
                }
        else:
            if o >= len(buf):
                return None
            o += 1
            glyphs += 1
            pages[x] += 1
            if x == 0:
                page0 += 1
            else:
                page_gt0 += 1
    return None


def scan_meb_files(amazon_dir: str, local_rows: list[str]):
    """Inventaria todos os arquivos *.MEB (tabelas de 1 e 2 niveis)."""
    groups = {}
    for prefix in ("ME_", "MC_", "MJ_"):
        files = []
        total_msgs = 0
        total_glyphs = 0
        unique_msgs: set[bytes] = set()
        codes: collections.Counter[int] = collections.Counter()
        pages: collections.Counter[int] = collections.Counter()
        bad = 0
        for path in sorted(glob.glob(os.path.join(amazon_dir, f"{prefix}*.MEB"))):
            name = os.path.basename(path)
            data = open(path, "rb").read()
            count = struct.unpack_from("<I", data, 0)[0]
            offs = [struct.unpack_from("<I", data, 4 + 4 * i)[0] for i in range(count)]
            # Detecta tabela de 2 niveis (usada por ME_HREG.MEB e MJ_HREG.MEB).
            two_level = False
            if count > 0 and all(o + 4 <= len(data) for o in offs):
                sub_tables = []
                ok = True
                for o in offs:
                    sc = struct.unpack_from("<I", data, o)[0]
                    if sc == 0 or sc > 5000 or o + 4 + 4 * sc > len(data):
                        ok = False
                        break
                    soffs = [
                        struct.unpack_from("<I", data, o + 4 + 4 * j)[0]
                        for j in range(sc)
                    ]
                    if soffs[0] != 4 + 4 * sc:
                        ok = False
                        break
                    sub_tables.append((o, soffs))
                two_level = ok
            else:
                sub_tables = []

            file_msgs = 0
            file_glyphs = 0
            sub_counts = []
            if two_level:
                for si, (base, soffs) in enumerate(sub_tables):
                    sub_counts.append(len(soffs))
                    for mi, mo in enumerate(soffs):
                        parsed = parse_message(data, base + mo)
                        if not parsed:
                            bad += 1
                            continue
                        file_msgs += 1
                        file_glyphs += parsed["glyphs"]
                        unique_msgs.add(parsed["raw"])
                        codes.update(parsed["codes"])
                        pages.update(parsed["pages"])
                        local_rows.append(
                            f"meb\tAMAZON/{name}#{si}.{mi}\t0x{base+mo:x}+{parsed['length']}\t{crc32_hex(parsed['raw'])}\t{parsed['glyphs']}"
                        )
            else:
                for mi, mo in enumerate(offs):
                    parsed = parse_message(data, mo)
                    if not parsed:
                        bad += 1
                        continue
                    file_msgs += 1
                    file_glyphs += parsed["glyphs"]
                    unique_msgs.add(parsed["raw"])
                    codes.update(parsed["codes"])
                    pages.update(parsed["pages"])
                    local_rows.append(
                        f"meb\tAMAZON/{name}#{mi}\t0x{mo:x}+{parsed['length']}\t{crc32_hex(parsed['raw'])}\t{parsed['glyphs']}"
                    )

            total_msgs += file_msgs
            total_glyphs += file_glyphs
            files.append(
                {
                    "file": name,
                    "size": len(data),
                    "two_level": two_level,
                    "sub_counts": sub_counts if two_level else None,
                    "messages": file_msgs,
                    "glyphs": file_glyphs,
                }
            )
        groups[prefix] = {
            "file_count": len(files),
            "messages": total_msgs,
            "unique_messages": len(unique_msgs),
            "glyphs": total_glyphs,
            "bad": bad,
            "codes": {f"0x{k:02x}": v for k, v in sorted(codes.items())},
            "pages": {str(k): v for k, v in sorted(pages.items())},
            "files": files,
        }
    return groups


def scan_eve_cmck(amazon_dir: str, local_rows: list[str]):
    """Inventaria mensagens em blocos CMCK dentro de arquivos *.EVE."""
    eve_files = sorted(glob.glob(os.path.join(amazon_dir, "*.EVE")))
    files_with_msgs = 0
    files_with_real_en = 0
    chunks_total = 0
    jp_msgs = 0
    en_msgs = 0
    en_space_placeholders = 0
    en_non_space = 0
    en_unique_non_space: set[bytes] = set()
    jp_glyphs = 0
    en_glyphs = 0
    jp_codes: collections.Counter[int] = collections.Counter()
    en_codes: collections.Counter[int] = collections.Counter()
    real_en_files = []

    for path in eve_files:
        name = os.path.basename(path)
        data = open(path, "rb").read()
        pos = 0
        chunks = []
        while (p := data.find(b"CMCK", pos)) >= 0:
            if p + 12 <= len(data):
                sz, cnt = struct.unpack_from("<II", data, p + 4)
                if 1 <= cnt <= 200 and p + 12 + 4 * cnt <= len(data) and sz < len(data):
                    offs = [struct.unpack_from("<I", data, p + 12 + 4 * i)[0] for i in range(cnt)]
                    if all(o >= 4 + 4 * cnt and p + 8 + o < len(data) for o in offs):
                        parsed = [parse_message(data, p + 8 + o) for o in offs]
                        if all(r is not None for r in parsed):
                            chunks.append((p, sz, cnt, parsed))
            pos = p + 4
        if not chunks:
            continue
        files_with_msgs += 1
        chunks_total += len(chunks)
        if len(chunks) == 2:
            # Rotulos de idioma por posicao sao inferidos; o contenedor nao os declara.
            for idx, r in enumerate(chunks[0][3]):
                jp_msgs += 1
                jp_glyphs += r["glyphs"]
                jp_codes.update(r["codes"])
                local_rows.append(
                    f"eve_cmck_jp\tAMAZON/{name}#{idx}\t0x{r['start']:x}+{r['length']}\t{crc32_hex(r['raw'])}\t{r['glyphs']}"
                )
            file_en_real = 0
            for idx, r in enumerate(chunks[1][3]):
                en_msgs += 1
                en_glyphs += r["glyphs"]
                en_codes.update(r["codes"])
                is_space = (r["glyphs"] == 1 and r["raw"].endswith(b"\x00\x00\x80"))
                local_rows.append(
                    f"eve_cmck_en\tAMAZON/{name}#{idx}\t0x{r['start']:x}+{r['length']}\t{crc32_hex(r['raw'])}\t{r['glyphs']}"
                )
                if is_space:
                    en_space_placeholders += 1
                else:
                    en_non_space += 1
                    file_en_real += 1
                    en_unique_non_space.add(r["raw"])
            if file_en_real:
                files_with_real_en += 1
                real_en_files.append({"file": name, "en_non_space": file_en_real, "total_pair": len(chunks[1][3])})

    return {
        "total_eve_files": len(eve_files),
        "files_with_message_chunks": files_with_msgs,
        "chunks_total": chunks_total,
        "jp_messages": jp_msgs,
        "jp_glyphs": jp_glyphs,
        "jp_codes": {f"0x{k:02x}": v for k, v in sorted(jp_codes.items())},
        "en_messages": en_msgs,
        "en_glyphs": en_glyphs,
        "en_space_placeholders": en_space_placeholders,
        "en_non_space": en_non_space,
        "en_unique_non_space": len(en_unique_non_space),
        "files_with_real_en": files_with_real_en,
        "en_codes": {f"0x{k:02x}": v for k, v in sorted(en_codes.items())},
        "real_en_files": real_en_files,
    }


def scan_staff_files(amazon_dir: str, local_rows: list[str]):
    """Inventaria os arquivos de creditos STAFF_*.DAT."""
    out = {}
    for suffix in ("FE", "TE", "FJ", "TJ"):
        name = f"STAFF_{suffix}.DAT"
        path = os.path.join(amazon_dir, name)
        if not os.path.isfile(path):
            continue
        data = open(path, "rb").read()
        o = 0
        tables = []
        for ti in range(2):
            n = struct.unpack_from("<H", data, o)[0]
            o += 2
            entries = []
            for ei in range(n):
                k = data[o]
                o += 1
                raw = data[o : o + k]
                local_rows.append(
                    f"staff\tAMAZON/{name}@0x{o:x}+0x{k:x}\t0x{o:x}+{k}\t{crc32_hex(raw)}\t{k}"
                )
                entries.append(raw)
                o += k
            tables.append(entries)
        rec_count = struct.unpack_from("<H", data, o)[0]
        o += 2
        end = o + 16 * rec_count
        out[name] = {
            "size": len(data),
            "parsed_end": end,
            "exact_fit": end == len(data),
            "names_count": len(tables[0]),
            "names_glyphs": sum(len(x) for x in tables[0]),
            "roles_count": len(tables[1]),
            "roles_glyphs": sum(len(x) for x in tables[1]),
            "sequence_records": rec_count,
        }
    return out


def scan_textures(files_dir: str):
    """Conta texturas PVRT unicas e ocorrencias por extensao."""
    seen: dict[str, tuple[str, int, int, int]] = {}
    per_ext: dict[str, list[int]] = collections.defaultdict(lambda: [0, 0, 0])
    candidates = sorted(
        glob.glob(os.path.join(files_dir, "*"))
        + glob.glob(os.path.join(files_dir, "AMAZON", "*"))
    )
    for path in candidates:
        if not os.path.isfile(path) or os.path.basename(path).upper() == "1ST_READ.BIN":
            continue
        ext = path.rsplit(".", 1)[-1].upper() if "." in os.path.basename(path) else ""
        data = open(path, "rb").read()
        per_ext[ext][0] += 1
        o = -1
        count = 0
        while (o := data.find(b"PVRT", o + 1)) >= 0:
            if o + 16 > len(data):
                continue
            ln, ty, w, h = struct.unpack_from("<IIHH", data, o + 4)
            if w not in VALID_DIMS or h not in VALID_DIMS or o + 8 + ln > len(data) + 16:
                continue
            count += 1
            digest = hashlib.sha1(data[o + 8 : o + 8 + ln]).hexdigest()
            seen.setdefault(digest, (os.path.basename(path), ty, w, h))
        per_ext[ext][1] += count
        if count:
            per_ext[ext][2] += 1
    return {
        "unique_pvrt": len(seen),
        "total_occurrences": sum(v[1] for v in per_ext.values()),
        "by_extension": {
            k: {"files": v[0], "occurrences": v[1], "files_with_pvrt": v[2]}
            for k, v in sorted(per_ext.items())
        },
    }


def main():
    parser = argparse.ArgumentParser(description="Mapeia fontes de texto de Illbleed (sem texto do jogo).")
    parser.add_argument("data_files", help="Pasta data/files extraida da copia do usuario.")
    parser.add_argument("--saida-local", help="Gera TSV local com enderecos e CRC-32 (nao versionar).")
    parser.add_argument("--resumo", help="Gera JSON com contagens e estatisticas (seguro para o repositorio).")
    args = parser.parse_args()

    amazon_dir = os.path.join(args.data_files, "AMAZON")
    local_rows: list[str] = ["# tipo\tendereco\toffset\tcrc32\tglifos"]
    summary = {
        "meb": scan_meb_files(amazon_dir, local_rows),
        "eve_cmck": scan_eve_cmck(amazon_dir, local_rows),
        "staff": scan_staff_files(amazon_dir, local_rows),
        "textures": scan_textures(args.data_files),
    }

    if args.saida_local:
        os.makedirs(os.path.dirname(os.path.abspath(args.saida_local)), exist_ok=True)
        with open(args.saida_local, "w", encoding="utf-8", newline="\n") as fh:
            fh.write("\n".join(local_rows) + "\n")
    if args.resumo:
        os.makedirs(os.path.dirname(os.path.abspath(args.resumo)), exist_ok=True)
        with open(args.resumo, "w", encoding="utf-8", newline="\n") as fh:
            json.dump(summary, fh, indent=2, ensure_ascii=False)
            fh.write("\n")
    else:
        print(json.dumps({
            "meb_totals": {k: {"files": v["file_count"], "messages": v["messages"], "unique": v["unique_messages"], "glyphs": v["glyphs"], "bad": v["bad"]} for k, v in summary["meb"].items()},
            "eve_cmck": {k: v for k, v in summary["eve_cmck"].items() if k != "real_en_files"},
            "staff": summary["staff"],
            "textures_unique": summary["textures"]["unique_pvrt"],
            "textures_total": summary["textures"]["total_occurrences"],
        }, indent=2, ensure_ascii=False))


if __name__ == "__main__":
    main()
