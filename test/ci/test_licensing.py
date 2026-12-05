"""Exercise installed license attribution and mixed-package metadata without compiling code."""
from pathlib import Path
import json
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class LicensingTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.source = self.root / "source"
        self.source.mkdir()
        self.build = self.root / "build"
        self.prefix = self.root / "install"
        for name in ("LICENSE", "NOTICE"):
            shutil.copyfile(ROOT / name, self.source / name)

    def run_command(self, *args):
        return subprocess.run(args, capture_output=True, text=True, encoding="utf-8", errors="replace")

    def package(self, extension=False, missing_terms=False):
        setup = ""
        if extension:
            setup = 'set(WSE_EXTENSION_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")\n'
            if not missing_terms:
                (self.source / "overlay-license").write_text("Example overlay terms.\n", encoding="utf-8")
                setup += ('set(WSE_EXTENSION_LICENSE_IDENTIFIER "LicenseRef-Example-Overlay")\n'
                          'set(WSE_EXTENSION_LICENSE_FILE "${CMAKE_CURRENT_SOURCE_DIR}/overlay-license")\n')
        cmake = ('cmake_minimum_required(VERSION 3.24)\nproject(LicenseFixture NONE)\n'
                 + setup + 'include("' + (ROOT / "cmake/WseLicensing.cmake").as_posix() + '")\n'
                 + 'configure_file(manifest.in wse-package.json @ONLY)\n'
                 + 'install(FILES "${CMAKE_CURRENT_BINARY_DIR}/wse-package.json" DESTINATION .)\n')
        (self.source / "CMakeLists.txt").write_text(cmake, encoding="utf-8")
        (self.source / "manifest.in").write_text(
            '{"version":"1.0.0","license":"@WSE_PACKAGE_LICENSE_EXPRESSION@",'
            '"license_files":[@WSE_PACKAGE_LICENSE_FILES_JSON@],"extension_commit":"'
            + ("example-revision" if extension else "none") + '"}', encoding="utf-8")
        result = self.run_command("cmake", "-S", str(self.source), "-B", str(self.build))
        if missing_terms:
            self.assertNotEqual(0, result.returncode)
            self.assertIn("requires its own license", result.stderr)
            return
        self.assertEqual(0, result.returncode, result.stdout + result.stderr)
        result = self.run_command("cmake", "--install", str(self.build), "--prefix", str(self.prefix))
        self.assertEqual(0, result.returncode, result.stdout + result.stderr)

    def metadata(self, succeeds=True):
        result = self.run_command(sys.executable, str(ROOT / "tools/release/make_release_metadata.py"),
                                  "--package-root", str(self.prefix))
        if succeeds:
            self.assertEqual(0, result.returncode, result.stdout + result.stderr)
            return json.loads((self.prefix / "sbom.cdx.json").read_text(encoding="utf-8"))
        self.assertNotEqual(0, result.returncode)
        self.assertFalse((self.prefix / "sbom.cdx.json").exists())

    def stage_gamepad(self):
        manifest_path = self.prefix / "wse-package.json"
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
        bootstrap = json.loads((ROOT / "bootstrap-manifest.json").read_text(encoding="utf-8"))
        pin = next(package for package in bootstrap["packages"] if package["name"] == "sdl3")
        catalog = {key: pin[key] for key in ("version", "license", "license_file", "notice_files")}
        catalog.update(bundled=True, source_url=pin["url"], source_sha256=pin["sha256"])
        manifest.update(components={"iui": True}, features={"iui_gamepad": True},
                        library_type="STATIC", dependency_catalog={"sdl3": catalog})
        manifest_path.write_text(json.dumps(manifest), encoding="utf-8")
        vendor = self.prefix / "vendor/sdl3"
        payload = [self.prefix / "bin/SDL3.dll", vendor / "lib/SDL3.lib"]
        payload += [self.prefix / f"include/wse/api/iui/device/{name}"
                    for name in ("Gamepad.h", "GamepadError.h")]
        payload += [vendor / name for name in [pin["license_file"], *pin["notice_files"]]]
        for path in payload:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"fixture")
        identity = {key: pin[key] for key in ("name", "version", "license", "license_file", "notice_files")}
        identity.update(source={"url": pin["url"], "sha256": pin["sha256"]},
                        target={"platform": "windows", "architecture": "x86_64", "linkage": "shared"})
        (vendor / "wse-dependency.json").write_text(json.dumps(identity), encoding="utf-8")
        return pin

    def test_gamepad_metadata_reports_the_source_digest_and_notices(self):
        self.package()
        pin = self.stage_gamepad()
        sdl = self.metadata()["components"][0]
        self.assertEqual("sdl3", sdl["name"])
        self.assertEqual(pin["version"], sdl["version"])
        self.assertEqual([{"license": {"id": "Zlib"}}], sdl["licenses"])
        self.assertEqual([{"type": "distribution", "url": pin["url"],
                           "hashes": [{"alg": "SHA-256", "content": pin["sha256"]}]}],
                         sdl["externalReferences"])
        self.assertNotIn("hashes", sdl)
        notices = (self.prefix / "THIRD_PARTY_NOTICES.md").read_text(encoding="utf-8")
        for path in [pin["license_file"], *pin["notice_files"]]:
            self.assertIn(f"vendor/sdl3/{path}", notices)

    def test_gamepad_rejects_missing_bundled_code_notice(self):
        self.package()
        pin = self.stage_gamepad()
        (self.prefix / "vendor/sdl3" / pin["notice_files"][0]).unlink()
        self.metadata(succeeds=False)

    def test_gamepad_rejects_sdl_runtime_in_disabled_package(self):
        self.package()
        runtime = self.prefix / "bin/SDL3.dll"
        runtime.parent.mkdir()
        runtime.write_bytes(b"unexpected SDL3")
        self.metadata(succeeds=False)

    def test_public_install_and_sbom_preserve_license_and_dependency_attribution(self):
        self.package()
        for name in ("LICENSE", "NOTICE"):
            self.assertEqual((ROOT / name).read_bytes(), (self.prefix / name).read_bytes())
        dependency = self.prefix / "vendor/example"
        dependency.mkdir(parents=True)
        (dependency / "COPYING").write_text("Example third-party terms.", encoding="utf-8")
        (dependency / "wse-dependency.json").write_text(json.dumps(
            {"name": "example", "license": "MIT", "license_file": "COPYING"}), encoding="utf-8")
        sbom = self.metadata()
        self.assertEqual([{"expression": "Apache-2.0"}], sbom["metadata"]["component"]["licenses"])
        self.assertEqual([{"license": {"name": "MIT"}}], sbom["components"][0]["licenses"])
        self.assertIn("vendor/example/COPYING", (self.prefix / "THIRD_PARTY_NOTICES.md").read_text())
        self.assertFalse((self.prefix / "LICENSE.extension").exists())

    def test_overlay_retains_both_terms_in_install_and_sbom(self):
        self.package(extension=True)
        self.assertEqual("Example overlay terms.\n", (self.prefix / "LICENSE.extension").read_text())
        self.assertEqual((ROOT / "LICENSE").read_bytes(), (self.prefix / "LICENSE").read_bytes())
        self.assertEqual([{"expression": "Apache-2.0 AND LicenseRef-Example-Overlay"}],
                         self.metadata()["metadata"]["component"]["licenses"])

    def test_overlay_without_terms_fails_configure(self):
        self.package(extension=True, missing_terms=True)

    def test_missing_notice_rejects_metadata(self):
        self.package()
        (self.prefix / "NOTICE").unlink()
        self.metadata(succeeds=False)

    def test_overlay_cannot_be_reported_as_apache_only(self):
        self.package(extension=True)
        path = self.prefix / "wse-package.json"
        manifest = json.loads(path.read_text())
        manifest["license"] = "Apache-2.0"
        path.write_text(json.dumps(manifest), encoding="utf-8")
        self.metadata(succeeds=False)

    def test_missing_overlay_notice_rejects_metadata(self):
        self.package(extension=True)
        (self.prefix / "LICENSE.extension").unlink()
        self.metadata(succeeds=False)

    def test_old_manifest_cannot_be_silently_relicensed(self):
        self.package()
        (self.prefix / "wse-package.json").write_text('{"version":"1.0.0"}', encoding="utf-8")
        self.metadata(succeeds=False)


if __name__ == "__main__":
    unittest.main()
