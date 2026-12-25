"""Check the real CMake archive gate on a warm tree, without editing vendor files."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


class ArchiveGate(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="ibcs-archive-")
        self.addCleanup(temp.cleanup)
        self.src = Path(temp.name) / "third_party"
        repo = Path(__file__).resolve().parents[2]
        shutil.copytree(repo / "third_party", self.src)
        self.tests = Path(temp.name) / "tests/third_party"
        shutil.copytree(repo / "tests/third_party", self.tests)
        self.build = Path(temp.name) / "build"
        self.configure()

    def configure(self, tests=True, error=None):
        result = subprocess.run(
            ["cmake", "-S", self.tests if tests else self.src, "-B",
             self.build if tests else self.build / "production", "-G", "Ninja"],
            capture_output=True, text=True, timeout=45)
        if error:
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(error, result.stderr)
        else:
            self.assertEqual(result.returncode, 0, result.stderr)

    def test_missing_runtime_archive(self):
        next(self.src.glob("libzmq-*.tar.gz")).unlink()
        self.configure(tests=False, error="missing offline archive")

    def test_changed_header_archive(self):
        with next(self.src.glob("cppzmq-*.tar.gz")).open("ab") as stream:
            stream.write(b"corruption")
        self.configure(error="SHA256 mismatch")

    def test_test_only_archive(self):
        next(self.tests.glob("googletest-*.tar.gz")).unlink()
        self.configure(tests=False)
        self.configure(error="missing offline archive")


if __name__ == "__main__":
    unittest.main(verbosity=2)
