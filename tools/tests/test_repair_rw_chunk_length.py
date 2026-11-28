import pathlib
import struct
import tempfile
import unittest
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))
from repair_rw_chunk_length import repair


class RepairChunkLengthTests(unittest.TestCase):
    def make_chunk(self, suffix=".txd", declared=99):
        chunk_type = 0x16 if suffix == ".txd" else 0x10
        return struct.pack("<III", chunk_type, declared, 0x1803FFFF) + b"payload"

    def test_repairs_only_length_and_preserves_payload(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            source = root / "source.txd"
            target = root / "fixed.txd"
            original = self.make_chunk()
            source.write_bytes(original)

            repair(source, target)

            result = target.read_bytes()
            self.assertEqual(result[:4], original[:4])
            self.assertEqual(struct.unpack_from("<I", result, 4)[0], len(result) - 12)
            self.assertEqual(result[8:], original[8:])
            self.assertEqual(source.read_bytes(), original)

    def test_refuses_to_overwrite_source(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = pathlib.Path(tmp) / "source.txd"
            source.write_bytes(self.make_chunk())
            with self.assertRaises(ValueError):
                repair(source, source)

    def test_refuses_wrong_chunk_type(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = pathlib.Path(tmp) / "wrong.txd"
            source.write_bytes(self.make_chunk(".dff"))
            with self.assertRaises(ValueError):
                repair(source, pathlib.Path(tmp) / "out.txd")


if __name__ == "__main__":
    unittest.main()
