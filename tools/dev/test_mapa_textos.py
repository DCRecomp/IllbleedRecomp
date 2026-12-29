"""Testes com dados sintéticos; não carregam conteúdo do jogo."""

import unittest

from tools.dev.mapa_textos import parse_message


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


if __name__ == "__main__":
    unittest.main()
