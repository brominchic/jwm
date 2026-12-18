"""Проверки внешнего интерфейса JWM. Нужна только стандартная библиотека."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

EXE = Path(sys.argv.pop(1)).resolve()
EXAMPLES = Path(__file__).resolve().parents[1] / "examples"
CASES = {
    "array": ("4 -7 0 5\n", "5\n0\n-7\n4\n"),
    "checkout": ("3\n", "Сколько комплектов?\nИтого, руб. 2550\n"),
    "churn": ("", "2026\n"),
    "exceptions": ("", "деление на ноль\n42\n"),
    "factorial": ("", "3628800\n"),
    "gcd": ("1071 462", "21\n"),
    "graph": ("", "1\n42\n"),
    "objects": ("", "1\n16\n"),
    "sum": ("10", "55\n"),
}


class Cli(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)

    def cli(self, *args, data="", code=0):
        completed = subprocess.run(
            [str(EXE), *map(str, args)], input=data, capture_output=True,
            encoding="utf-8", timeout=15, cwd=self.folder,
        )
        self.assertEqual(completed.returncode, code, (args, completed.stderr))
        self.assertNotIn("runtime error:", completed.stderr)
        self.assertNotIn("AddressSanitizer", completed.stderr)
        return completed

    def test_examples(self):
        self.assertEqual({p.stem for p in EXAMPLES.glob("*.asm")}, set(CASES))
        for name, (data, expected) in CASES.items():
            src = EXAMPLES / (name + ".asm")
            binary = self.folder / (name + ".jwb")
            listing = self.folder / (name + " разбор.asm")
            with self.subTest(program=name):
                self.cli("asm", src, "-o", binary)
                self.assertEqual(binary.read_bytes()[:4], b"JWM\x01")
                self.assertIn("OK", self.cli("check", binary).stdout)
                self.cli("disasm", binary, "-o", listing)
                self.assertEqual(self.cli("disasm", listing).stdout, listing.read_text(encoding="utf-8"))
                for args in [(src,), (binary,), (listing,), (binary, "--gc-stress", "--heap=16")]:
                    result = self.cli("run", *args, data=data)
                    self.assertEqual(result.stdout, expected, args)
                    self.assertEqual(result.stderr, "")

    def test_gc(self):
        graph = self.cli("run", EXAMPLES / "graph.asm", "--heap=9", "--gc-log", "--stats")
        self.assertIn("before=9 after=6 moved=2 reclaimed=3", graph.stderr)
        self.assertIn("before=6 after=0 moved=0 reclaimed=6", graph.stderr)
        tiny = self.cli("run", EXAMPLES / "churn.asm", "--heap=8", "--stats")
        self.assertEqual(tiny.stdout, "2026\n")
        self.assertIn("allocations=10001 gc=3333 moved=3333 reclaimed=19998 peak=8", tiny.stderr)

    def test_catch_and_trace(self):
        result = self.cli("run", EXAMPLES / "exceptions.asm", "--trace")
        self.assertIn("ZeroDivision unwind=2", result.stderr)
        self.assertIn("div r2<- r1=84 r0=0", result.stderr)
        self.assertEqual(result.stdout, CASES["exceptions"][1])
        for data, msg in [("0", "от 1 до 10000"), ("x", "int64"), ("", "конец ввода")]:
            result = self.cli("run", EXAMPLES / "checkout.asm", data=data)
            self.assertIn(msg, result.stdout)
            self.assertNotIn("Итого", result.stdout)

    def test_bad_programs(self):
        cases = [
            ("uninitialized", 2, "строка 6", []),
            ("bounds", 1, "Bounds", []),
            ("loop", 1, "лимит шагов", ["--max-steps=10"]),
            ("memory", 1, "недостаточно памяти", ["--heap=4"]),
        ]
        for name, code, message, flags in cases:
            src = EXAMPLES / "errors" / (name + ".asm")
            result = self.cli("run", src, *flags, code=code)
            self.assertIn(message, result.stderr)
            if code == 1:
                self.cli("asm", src, "-o", "bad.jwb")
                binary = self.cli("run", "bad.jwb", *flags, code=code)
                self.assertEqual(result.stderr.split(": ", 1)[1], binary.stderr.split(": ", 1)[1])

    def test_runtime_checks(self):
        src = self.folder / "test.asm"
        for code, kind in [
            ("lit r0 -1\narray r1 r0", "Size"),
            ("lit r0 0\narray r1 r0\nstore r1 r0 r0", "Bounds"),
            ("null r1\nget r0 r1 x", "Null"),
            ("text r1 \"abc\"\nadd r2 r1 r1", "Type"),
            ("new r0 C\nget r1 r0 y", "Member"),
            ("new r0 C\ninvoke r1 absent r0", "Member"),
            ("lit r0 0\nmod r1 r0 r0", "ZeroDivision"),
            ("lit r0 42\nthrow r0", "User"),
        ]:
            src.write_text(f".class C - x\n.func main 0\n{code}\nhalt\n.end\n", encoding="utf-8")
            self.assertIn(kind, self.cli("run", src, code=1).stderr)

    def test_arguments_and_files(self):
        self.assertIn("--heap", self.cli("--help").stdout)
        self.cli("run", "absent.asm", code=2)
        self.cli("run", EXAMPLES / "sum.asm", "--heap=0", code=64)
        self.cli("asm", EXAMPLES / "sum.asm", code=64)
        src = self.folder / "source.asm"
        original = b".func main 0\nhalt\n.end"
        src.write_bytes(original)
        self.cli("asm", src, "-o", src, code=64)
        self.assertEqual(src.read_bytes(), original)
        bad = self.folder / "broken.jwb"
        bad.write_bytes(b"JWM\x01\x00\x00\x00\x00bad")
        self.assertIn("контрольная сумма", self.cli("run", bad, code=2).stderr)


if __name__ == "__main__":
    unittest.main(verbosity=2)
