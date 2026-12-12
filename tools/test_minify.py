"""Production packaging regressions: python3 -m unittest discover -s tools."""

import contextlib
import gzip
from html.parser import HTMLParser
import importlib.util
import io
from pathlib import Path
import tempfile
import unittest


TOOLS = Path(__file__).resolve().parent
SPEC = importlib.util.spec_from_file_location("minify", TOOLS / "minify.py")
minify = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(minify)


class AssetReferences(HTMLParser):
    def __init__(self):
        super().__init__()
        self.paths = set()

    def handle_starttag(self, tag, attrs):
        attrs = dict(attrs)
        if tag not in ("script", "link"):
            return
        path = attrs.get("src" if tag == "script" else "href")
        if path and not path.startswith("data:"):
            self.paths.add(path)


class MinifyTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.source = Path(self.temp.name) / "source"
        self.source.mkdir()
        self.output = Path(self.temp.name) / "dist"

    def asset(self, path, data):
        target = self.source / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
        return target

    def package(self, source=None, compress=False):
        args = ["--in", str(source or self.source), "--out", str(self.output)]
        if compress:
            args.append("--gzip")
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(minify.main(args), 0)
        return {p.relative_to(self.output).as_posix() for p in self.output.rglob("*") if p.is_file()}

    def test_only_production_locations_are_published(self):
        assets = {
            "index.html": b"<!-- comment --> <html> body </html> ",
            "style.css": b"/* comment */ body { color: red; }",
            "js/app.js": b"// comment\nconst value = 'kept';\n",
            "js/components/chart.js": b"const chart = 1;\n",
            "js/sections/logs.js": b"const logs = 1;\n",
        }
        for path, data in assets.items():
            self.asset(path, data)
        for path in (
            "playwright.config.js", "other.html", "other.css", "package.json",
            "tests/test.js", "node_modules/package/index.js", "test-results/report.html",
            "js/tests/test.js", "js/node_modules/package.js", "js/components/tests/test.js",
            "js/sections/node_modules/package.js", "js/components/notes.html",
        ):
            self.asset(path, b"not a production asset")

        files = self.package(compress=True)
        self.assertEqual(files, set(assets) | {path + ".gz" for path in assets})
        for path, original in assets.items():
            payload = (self.output / path).read_bytes()
            self.assertEqual(payload.decode(), minify.minify_by_ext(path, original.decode()))
            self.assertEqual(gzip.decompress((self.output / (path + ".gz")).read_bytes()), payload)
        compressed = (self.output / "js/app.js.gz").read_bytes()
        self.package(compress=True)
        self.assertEqual((self.output / "js/app.js.gz").read_bytes(), compressed)

    def test_binary_non_assets_are_filtered_before_decoding(self):
        self.asset("index.html", b"<html></html>")
        for path in ("image.png", "js/font.woff2", "tests/binary.js", "node_modules/binary.js"):
            self.asset(path, b"\xff\xfe\x00\x80")
        self.assertEqual(self.package(), {"index.html"})

    def test_invalid_production_text_is_not_silently_discarded(self):
        self.asset("js/app.js", b"\xff\xfe")
        with self.assertRaises(UnicodeDecodeError):
            self.package()

    def test_nested_output_is_not_used_as_input(self):
        self.asset("index.html", b"<html></html>")
        self.output = self.source / "js"
        stale = self.asset("js/previous.js", b"\xff")
        self.assertEqual(self.package(), {"index.html", "previous.js"})
        self.assertEqual(stale.read_bytes(), b"\xff")
        self.assertFalse((self.output / "js").exists())

    def test_symlink_files_and_directories_are_not_published(self):
        outside = Path(self.temp.name) / "outside"
        outside.mkdir()
        (outside / "app.js").write_bytes(b"\xff")
        (self.source / "index.html").symlink_to(outside / "app.js")
        (self.source / "js").symlink_to(outside, target_is_directory=True)
        self.assertEqual(self.package(), set())
        (self.source / "js").unlink()
        (self.source / "js").mkdir()
        (self.source / "js/app.js").symlink_to(outside / "app.js")
        (self.source / "js/components").symlink_to(outside, target_is_directory=True)
        self.assertEqual(self.package(), set())

    def test_current_ui_references_are_preserved(self):
        for ui in ("webui", "testui"):
            with self.subTest(ui=ui):
                source = TOOLS.parent / ui
                self.output = Path(self.temp.name) / (ui + "_dist")
                files = self.package(source, compress=True)
                references = AssetReferences()
                references.feed((source / "index.html").read_text(encoding="utf-8"))
                self.assertTrue(references.paths)
                self.assertIn("index.html", files)
                for path in references.paths:
                    self.assertIn(path, files)
                    self.assertIn(path + ".gz", files)
                self.assertFalse(any(path.startswith(("tests/", "node_modules/")) for path in files))


if __name__ == "__main__":
    unittest.main()
