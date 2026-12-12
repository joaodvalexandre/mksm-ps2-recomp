"""Tests for tools/save_tool.py on synthetic files. Run: python3 -I -m unittest discover -s tools/tests"""
import glob
import os
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import save_tool as st  # noqa: E402


def reference_crc(data):
    """Bitwise implementation of the game's routine (the same as src/mksm_overrides.cpp saveDataCrc)."""
    table = []
    for i in range(256):
        v = i
        for _ in range(8):
            v = (v >> 1) ^ 0xEDB88320 if v & 1 else v >> 1
        table.append(v)
    crc = 0
    for b in data:
        crc = (crc >> 8) ^ table[(crc ^ b) & 0xFF]
    return crc


def make_save(used=(1, 2)):
    d = bytearray(st.FILE_SIZE)
    for i in range(st.FILE_SIZE):
        d[i] = (i * 7) & 0xFF if i < st.SLOTS_OFFSET else 0
    for i in range(st.SLOT_COUNT):
        st.clear_slot(d, i)
    for n in used:
        s, _ = st.slot_range(n - 1)
        for k in range(0x100, 0x200):
            d[s + k] = (k + n) & 0xFF
        struct.pack_into("<I", d, s + st.USED_OFFSET, 1)
        struct.pack_into("<I", d, s + st.EMPTY_MARK_OFFSET, 0)
        struct.pack_into("<I", d, s + st.PLAYER_RECORDS + 4, 3000)
    st.set_crc(d)
    return d


class SaveToolTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.path = os.path.join(self.dir.name, "BESLES-53524")
        self.data = make_save()
        with open(self.path, "wb") as f:
            f.write(self.data)
        self.saved_backup_dir = st.BACKUP_DIR
        st.BACKUP_DIR = os.path.join(self.dir.name, "backups")

    def tearDown(self):
        st.BACKUP_DIR = self.saved_backup_dir
        self.dir.cleanup()

    def backups(self):
        return glob.glob(os.path.join(st.BACKUP_DIR, "BESLES-53524.bak-*"))

    def test_backup_outside_the_save_folder(self):
        self.assertEqual(st.main(["backup", self.path]), 0)
        self.assertEqual(len(self.backups()), 1)
        self.assertEqual(sorted(os.listdir(self.dir.name)), ["BESLES-53524", "backups"])

    def test_crc_matches_reference(self):
        data = bytes(self.data[4:])
        self.assertEqual(st.crc_of(data), reference_crc(data))
        self.assertEqual(st.stored_crc(self.data), reference_crc(data))

    def test_layout_constants(self):
        self.assertEqual(st.SLOTS_OFFSET + 9 * st.SLOT_SIZE + 4, st.FILE_SIZE)

    def test_verify_ok(self):
        self.assertEqual(st.main(["verify", self.path]), 0)

    def test_verify_detects_corruption(self):
        bad = bytearray(self.data)
        bad[0x500] ^= 1
        with open(self.path, "wb") as f:
            f.write(bad)
        self.assertEqual(st.main(["verify", self.path]), 1)
        self.assertEqual(st.main(["info", self.path]), 2)

    def test_verify_detects_size(self):
        with open(self.path, "ab") as f:
            f.write(b"\0")
        self.assertEqual(st.main(["verify", self.path]), 1)
        self.assertEqual(st.main(["fix-crc", self.path]), 1)
        self.assertEqual(self.backups(), [])

    def test_fix_crc(self):
        bad = bytearray(self.data)
        bad[0x500] ^= 1
        with open(self.path, "wb") as f:
            f.write(bad)
        self.assertEqual(st.main(["fix-crc", self.path]), 0)
        self.assertEqual(st.main(["verify", self.path]), 0)
        self.assertEqual(len(self.backups()), 1)
        with open(self.backups()[0], "rb") as f:
            self.assertEqual(f.read(), bytes(bad))

    def test_fix_crc_noop(self):
        self.assertEqual(st.main(["fix-crc", self.path]), 0)
        self.assertEqual(self.backups(), [])

    def test_delete(self):
        self.assertEqual(st.main(["delete", self.path, "1"]), 0)
        with open(self.path, "rb") as f:
            new = bytearray(f.read())
        self.assertEqual(len(new), st.FILE_SIZE)
        self.assertTrue(st.slot_is_blank(new, 0))
        self.assertFalse(st.slot_used(new, 0))
        self.assertTrue(st.slot_used(new, 1))
        s2, e2 = st.slot_range(1)
        self.assertEqual(new[s2:e2], self.data[s2:e2])
        self.assertEqual(st.stored_crc(new), reference_crc(bytes(new[4:])))
        # everything outside slot 1 and the CRC is unchanged
        s1, e1 = st.slot_range(0)
        self.assertEqual(new[4:s1], self.data[4:s1])
        self.assertEqual(new[e1:], self.data[e1:])
        self.assertEqual(len(self.backups()), 1)

    def test_delete_refuses_unused_and_range(self):
        self.assertEqual(st.main(["delete", self.path, "5"]), 1)
        self.assertEqual(st.main(["delete", self.path, "0"]), 1)
        self.assertEqual(st.main(["delete", self.path, "10"]), 1)
        self.assertEqual(self.backups(), [])
        with open(self.path, "rb") as f:
            self.assertEqual(f.read(), bytes(self.data))

    def test_delete_all(self):
        st.main(["delete", self.path, "1"])
        st.main(["delete", self.path, "2"])
        with open(self.path, "rb") as f:
            new = bytearray(f.read())
        self.assertFalse(any(st.slot_used(new, i) for i in range(9)))
        self.assertEqual(st.main(["verify", self.path]), 0)
        self.assertEqual(len(self.backups()), 2)

    def test_backup_command(self):
        self.assertEqual(st.main(["backup", self.path]), 0)
        self.assertEqual(st.main(["backup", self.path]), 0)
        self.assertEqual(len(self.backups()), 2)

    def test_failed_write_leaves_no_file_beside_the_save(self):
        real_replace = st.os.replace

        def locked(src, dst):
            raise PermissionError("the save is open in another program")

        st.os.replace = locked
        try:
            with self.assertRaises(PermissionError):
                st.write_safely(self.path, b"x" * len(self.data))
        finally:
            st.os.replace = real_replace
        self.assertEqual(sorted(os.listdir(self.dir.name)), ["BESLES-53524", "backups"])
        with open(self.path, "rb") as f:
            self.assertEqual(f.read(), self.data)

    def test_info_ok(self):
        self.assertEqual(st.main(["info", self.path]), 0)

    def test_copy_slot_within_one_save(self):
        self.assertEqual(st.main(["copy-slot", self.path, "2", self.path, "5"]), 0)
        with open(self.path, "rb") as f:
            new = bytearray(f.read())
        a, b = st.slot_range(1), st.slot_range(4)
        self.assertEqual(new[a[0]:a[1]], new[b[0]:b[1]])
        self.assertTrue(st.slot_used(new, 4))
        self.assertEqual(st.stored_crc(new), st.crc_of(bytes(new[4:])))
        self.assertEqual(st.main(["verify", self.path]), 0)
        self.assertEqual(len(self.backups()), 1)

    def test_copy_slot_between_saves_keeps_the_rest(self):
        other = os.path.join(self.dir.name, "other")
        blank = make_save(used=())
        with open(other, "wb") as f:
            f.write(blank)
        self.assertEqual(st.main(["copy-slot", self.path, "1", other, "9"]), 0)
        with open(other, "rb") as f:
            new = bytearray(f.read())
        self.assertTrue(st.slot_used(new, 8))
        d0, d1 = st.slot_range(8)
        self.assertEqual(new[:d0][4:], blank[:d0][4:])
        self.assertEqual(new[d1:], blank[d1:])
        self.assertEqual(st.main(["verify", other]), 0)

    def test_copy_slot_refuses_an_unused_source(self):
        self.assertEqual(st.main(["copy-slot", self.path, "4", self.path, "5"]), 1)
        self.assertEqual(st.main(["copy-slot", self.path, "1", self.path, "10"]), 1)
        self.assertEqual(self.backups(), [])

    def test_parts_cover_the_file(self):
        self.assertEqual(st.PARTS[0][1], 0)
        self.assertEqual(st.PARTS[-1][2], st.FILE_SIZE)
        for (_, _, end), (_, start, _) in zip(st.PARTS, st.PARTS[1:]):
            self.assertEqual(end, start)
        self.assertEqual(st.main(["parts", self.path]), 0)

    def test_diff_names_the_part(self):
        other = os.path.join(self.dir.name, "other")
        changed = bytearray(self.data)
        changed[0x48] ^= 0xFF
        changed[0x700] ^= 0xFF
        changed[st.SLOTS_OFFSET + st.SLOT_SIZE + 0x10] ^= 1
        with open(other, "wb") as f:
            f.write(changed)
        self.assertEqual(st.part_of(0x48), "options")
        self.assertEqual(st.part_of(0x700), "world")
        self.assertEqual(st.part_of(st.SLOTS_OFFSET + st.SLOT_SIZE + 0x10), "slot 2 +0x10")
        self.assertEqual(st.main(["diff", self.path, other]), 0)


if __name__ == "__main__":
    unittest.main()
