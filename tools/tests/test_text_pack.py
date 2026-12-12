"""Tests for tools/text_pack.py on small synthetic packs (never game text)."""
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
import text_pack as tp  # noqa: E402


def issues(pack_text, base_text=None):
    pack = tp.parse(pack_text.encode("utf-8") if isinstance(pack_text, str) else pack_text)
    base = tp.parse(base_text.encode("utf-8")) if base_text else None
    return tp.check(pack, base)


def messages(found, level=None):
    return [m for l, _, m in found if level is None or l == level]


class DecodeTest(unittest.TestCase):
    def test_escapes(self):
        self.assertEqual(tp.decode_value(rb"a\nb\tc\sd\\e\x41")[0], b"a\nb\tc d\\eA")

    def test_trailing_backslash_and_short_hex_stay_literal(self):
        self.assertEqual(tp.decode_value(b"ab\\")[0], b"ab\\")
        self.assertEqual(tp.decode_value(rb"\x4")[0], rb"\x4")
        self.assertEqual(tp.decode_value(rb"\xZZ")[0], rb"\xZZ")
        self.assertEqual(tp.decode_value(rb"\q")[0], rb"\q")

    def test_utf8_to_latin1(self):
        self.assertEqual(tp.decode_value("é ü ß".encode())[0], b"\xE9 \xFC \xDF")

    def test_typographic_replacements(self):
        text = "‘a’ “b” – — …"
        self.assertEqual(tp.decode_value(text.encode())[0], b"'a' \"b\" - - ...")

    def test_outside_latin1_becomes_question_mark(self):
        out, n = tp.decode_value("a中b\U0001F600".encode())
        self.assertEqual((out, n), (b"a?b?", 2))

    def test_truncated_lead_byte_is_kept_as_a_byte(self):
        self.assertEqual(tp.decode_value(b"x\xC3")[0], b"x\xC3")
        # quirk of decodePackValue: a 3-byte sequence cut at the end is read as a 2-byte one
        self.assertEqual(tp.decode_value(b"x\xE2\x80")[0], b"x\x80")

    def test_nul_escape_is_kept_but_a_nul_code_point_is_a_question_mark(self):
        self.assertEqual(tp.decode_value(rb"a\x00b")[0], b"a\x00b")
        self.assertEqual(tp.decode_value(b"a\xC0\x80b")[0], b"a?b")


class ParseTest(unittest.TestCase):
    def test_header_sections_and_values(self):
        pack = tp.parse(b"\xEF\xBB\xBF# c\r\nlanguage = xx\r\nbase = FR\r\n\r\n[system]\r\n3 = a\r\n[text]\r\n"
                        b"  7 =  b \r\n[port]\r\ndelete_title = T\r\n")
        self.assertEqual(pack.base, "fr")
        self.assertEqual(pack.strings["system"], {3: b"a"})
        self.assertEqual(pack.strings["text"], {7: b"b"})
        self.assertEqual(pack.port, {"delete_title": b"T"})
        self.assertEqual(pack.issues, [])

    def test_edge_spaces_need_escapes(self):
        pack = tp.parse(b"[text]\n1 = \\sa\\s \n")
        self.assertEqual(pack.strings["text"][1], b" a ")

    def test_last_line_without_newline_and_empty_value(self):
        pack = tp.parse(b"[text]\n1 =\n2 = x")
        self.assertEqual(pack.strings["text"], {1: b"", 2: b"x"})

    def test_line_without_equals(self):
        found = issues("[text]\nhello\n")
        self.assertEqual(len(messages(found, "error")), 1)
        self.assertEqual(found[0][1], 2)

    def test_unknown_section_skips_its_lines(self):
        pack = tp.parse(b"[other]\n1 = x\n[text]\n2 = y\n")
        self.assertEqual(pack.strings["text"], {2: b"y"})
        self.assertTrue(any("unknown section" in m for m in messages(pack.issues)))

    def test_bad_numbers(self):
        found = issues("[text]\nabc = x\n-1 = x\n65536 = x\n65535 = ok\n١ = x\n")
        self.assertEqual(len(messages(found, "error")), 4)

    def test_bad_base(self):
        pack = tp.parse(b"base = pt\n")
        self.assertEqual(pack.base, "en")
        self.assertEqual(len(pack.issues), 1)

    def test_unknown_port_key_is_a_warning(self):
        found = issues("[port]\ndelete_title = a\nnope = b\n")
        self.assertEqual(len(messages(found, "warning")), 1)
        self.assertEqual(messages(found, "error"), [])

    def test_duplicate_id_warns(self):
        found = issues("[text]\n1 = a\n1 = b\n")
        self.assertEqual(len(messages(found, "warning")), 1)

    def test_characters_that_become_question_marks(self):
        found = issues("[text]\n1 = 中\n")
        self.assertEqual(len(messages(found, "error")), 1)

    def test_missing_glyphs(self):
        found = issues("[text]\n1 = não\n2 = «»\n3 = ok áç\n")
        self.assertEqual(len(messages(found, "warning")), 2)

    def test_escaped_hex_glyph_is_also_flagged(self):
        found = issues("[text]\n1 = n\\xE3o\n")
        self.assertEqual(len(messages(found, "warning")), 1)


BASE = "[system]\n1 = Slot %d of %s\n[text]\n1 = Hello\n2 = Size: %d%% used\n3 = Save %s in %d\n"


class BaseTest(unittest.TestCase):
    def test_unknown_id(self):
        found = issues("[text]\n4 = x\n[system]\n2 = y\n", BASE)
        self.assertEqual(len(messages(found, "error")), 2)

    def test_format_sequence(self):
        self.assertEqual(issues("[system]\n1 = Ranhura %d de %s\n", BASE), [])
        self.assertEqual(len(messages(issues("[system]\n1 = Ranhura %s de %d\n", BASE), "error")), 1)
        self.assertEqual(len(messages(issues("[system]\n1 = Ranhura %d\n", BASE), "error")), 1)
        self.assertEqual(len(messages(issues("[text]\n1 = Ola %d\n", BASE), "error")), 1)

    def test_percent_percent_is_not_a_format(self):
        self.assertEqual(issues("[text]\n2 = Tamanho: %d%% usado\n", BASE), [])
        self.assertEqual(issues("[text]\n2 = Tamanho: %d usado\n", BASE), [])

    def test_much_longer_warns(self):
        found = issues("[text]\n1 = " + "x" * 80 + "\n", BASE)
        self.assertEqual(len(messages(found, "warning")), 1)
        self.assertEqual(issues("[text]\n1 = " + "x" * 20 + "\n", BASE), [])

    def test_base_is_compared_decoded(self):
        base = "[text]\n1 = A\\nB %d\n"
        self.assertEqual(issues("[text]\n1 = C\\nD %d\n", base), [])


class DiffTest(unittest.TestCase):
    def test_diff(self):
        old = tp.parse(b"[system]\n1 = a\n[text]\n1 = a\n2 = b\n3 = c\n[port]\ndelete_title = x\n")
        new = tp.parse(b"[system]\n1 = a\n[text]\n1 = z\n3 = c\n4 = d\n[port]\ndelete_title = y\n")
        self.assertEqual(tp.diff(old, new), [("text", 1, "changed"), ("text", 2, "removed"),
                                              ("text", 4, "added"), ("port", "delete_title", "changed")])


class CommandLineTest(unittest.TestCase):
    def run_main(self, *args):
        import io
        import contextlib
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = tp.main(list(args))
        return code, out.getvalue()

    def test_check_and_diff_exit_codes(self):
        with tempfile.TemporaryDirectory() as d:
            good, bad, base = (os.path.join(d, n) for n in ("good.txt", "bad.txt", "base.txt"))
            with open(base, "w") as f:
                f.write(BASE)
            with open(good, "w", encoding="utf-8") as f:
                f.write("base = en\n[text]\n1 = Olá\n")
            with open(bad, "w", encoding="utf-8") as f:
                f.write("[text]\n9 = x\nnolinha\n")
            code, out = self.run_main("check", good, "--base", base)
            self.assertEqual(code, 0, out)
            code, out = self.run_main("check", bad, "--base", base)
            self.assertEqual(code, 1)
            self.assertIn("error:", out)
            code, out = self.run_main("diff", base, good)
            self.assertEqual(code, 0)
            self.assertIn("[text] 1: changed", out)

    def test_strict(self):
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "p.txt")
            with open(p, "w", encoding="utf-8") as f:
                f.write("[text]\n1 = não\n")
            self.assertEqual(self.run_main("check", p)[0], 0)
            self.assertEqual(self.run_main("check", p, "--strict")[0], 1)


class PortStringsTest(unittest.TestCase):
    def test_fallback_list_equals_the_source_table(self):
        source = tp.source_port_strings()
        self.assertIsNotNone(source, "kPortStrings not found in src/mksm_overrides.cpp")
        self.assertEqual(list(source), list(tp.PORT_STRINGS))
        self.assertEqual(source, tp.PORT_STRINGS)

    def test_new_keys_are_known(self):
        found = issues("[port]\nlabel_versus = Modo\npc_volume = Volume\npc_save = Guardar\n")
        self.assertEqual(messages(found, "warning"), [])

    def test_unknown_key_still_warns(self):
        found = issues("[port]\nnot_a_key = x\n")
        self.assertEqual(len(messages(found, "warning")), 1)


if __name__ == "__main__":
    unittest.main()
