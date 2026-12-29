"""Testes com dados sintéticos; não carregam conteúdo do jogo."""

import os
import struct
import tempfile
import unittest

from tools.dev.mapa_textos import parse_message, scan_eve_cmck


def bloco(tag, dados):
    return tag + struct.pack("<I", len(dados)) + dados


def tabela(*mensagens):
    offs, corpo = [], b""
    for m in mensagens:
        offs.append(4 + 4 * len(mensagens) + len(corpo))
        corpo += m
    return struct.pack(f"<{len(offs) + 1}I", len(offs), *offs) + corpo


def comando(quadro, op, idioma=0, numero=0):
    return struct.pack("<Hhii", quadro, op, idioma, numero).ljust(64, b"\0")


VAZIA = b"\x00\x00\x80"
LETRA = b"\x01\x05\x80"


class ParseMessageTests(unittest.TestCase):
    def test_reads_glyph_and_control_arguments_without_text(self):
        # Dois glifos arbitrários, 0x85 com dois argumentos e terminador.
        result = parse_message(bytes((1, 0, 0x85, 7, 9, 2, 0, 0x80)), 0)
        self.assertIsNotNone(result)
        self.assertEqual(result["glyphs"], 2)
        self.assertEqual(result["codes"][0x85], 1)
        self.assertEqual(result["arg_vals"][0x85][(7, 9)], 1)
        self.assertEqual(result["end"], 8)

    def test_rejects_unknown_control_code(self):
        self.assertIsNone(parse_message(bytes((0x91,)), 0))

    def test_rejects_truncated_control_arguments(self):
        self.assertIsNone(parse_message(bytes((0x85, 7)), 0))


class ScanEveTests(unittest.TestCase):
    def varre(self, *blocos):
        with tempfile.TemporaryDirectory() as pasta:
            with open(os.path.join(pasta, "X.EVE"), "wb") as fh:
                fh.write(b"".join(bloco(b"CMCK", b) + bloco(b"POF0", b"\0" * 4) for b in blocos))
            return scan_eve_cmck(pasta, [])

    def test_ingles_e_o_terceiro_bloco_e_conta_o_que_o_comando_mostra(self):
        comandos = (comando(1, 7, -1, 0) + comando(2, 7, 0, 1) + comando(3, 8)
                    + comando(0, -1) + comando(9, 7, -1, 1))
        r = self.varre(comandos, tabela(LETRA, LETRA), tabela(VAZIA, LETRA))
        self.assertEqual(r["bad_files"], [])
        self.assertEqual((r["jp"]["shown_text"], r["jp"]["shown_blank"]), (2, 0))
        self.assertEqual((r["en"]["shown_text"], r["en"]["shown_blank"]), (0, 1))
        self.assertEqual(r["en"]["text_never_shown"], 1)

    def test_evento_so_com_comandos_nao_tem_mensagem(self):
        r = self.varre(comando(0, -1))
        self.assertEqual(r["files_by_cmck_count"], {"1": 1})
        self.assertEqual(r["jp"]["messages"], 0)

    def test_tabela_fora_do_bloco_e_recusada(self):
        ruim = struct.pack("<II", 1, 400)
        self.assertEqual(self.varre(comando(0, -1), ruim, ruim)["bad_files"], ["X.EVE"])


if __name__ == "__main__":
    unittest.main()
