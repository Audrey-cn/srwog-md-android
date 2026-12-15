import tempfile
from pathlib import Path
import unittest
from zipfile import ZipFile

from check_release_apk import ArtifactError, KEEP_CLASSES, REQUIRED_NATIVE, verify_apk


class ReleaseGateTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.apk = Path(temp.name, "test.apk")
        self.mapping = Path(temp.name, "mapping.txt")
        self.mapping.write_text(
            "# compiler: R8\n" + "\n".join(f"{c} -> {c}:" for c in KEEP_CLASSES),
            encoding="utf-8",
        )

    def write_apk(self, *extra):
        with ZipFile(self.apk, "w") as apk:
            for name in ("AndroidManifest.xml", "resources.arsc", "classes.dex", *extra):
                apk.writestr(name, b"test fixture")

    def test_unsigned_java_only(self):
        self.write_apk()
        verify_apk(self.apk, self.mapping, java_only=True)

    def test_local_requires_native_libraries(self):
        self.write_apk()
        with self.assertRaisesRegex(ArtifactError, "libmain.so or libSDL3.so"):
            verify_apk(self.apk, self.mapping)
        self.write_apk(*REQUIRED_NATIVE)
        verify_apk(self.apk, self.mapping)

    def test_java_only_rejects_generated_native_code(self):
        self.write_apk(*REQUIRED_NATIVE)
        with self.assertRaisesRegex(ArtifactError, "native libraries"):
            verify_apk(self.apk, self.mapping, java_only=True)

    def test_rejects_game_payload(self):
        for name in ("assets/anything", "res/raw/game.elf", "guest_image.bin", "res/raw/eboot.bin"):
            with self.subTest(name=name):
                self.write_apk(name)
                with self.assertRaisesRegex(ArtifactError, "forbidden asset"):
                    verify_apk(self.apk, self.mapping, java_only=True)

    def test_rejects_wrong_abi_and_archive_paths(self):
        for name in ("lib/x86/libmain.so", "../classes2.dex", "/classes2.dex"):
            with self.subTest(name=name):
                self.write_apk(name)
                with self.assertRaises(ArtifactError):
                    verify_apk(self.apk, self.mapping, java_only=True)

    def test_java_only_rejects_v1_signature(self):
        self.write_apk("META-INF/CERT.SF")
        with self.assertRaisesRegex(ArtifactError, "v1 signature"):
            verify_apk(self.apk, self.mapping, java_only=True)

    def test_rejects_missing_r8_mapping(self):
        self.write_apk()
        self.mapping.write_text("", encoding="utf-8")
        with self.assertRaisesRegex(ArtifactError, "R8 compiler metadata"):
            verify_apk(self.apk, self.mapping, java_only=True)

    def test_rejects_renamed_jni_classes(self):
        self.write_apk()
        self.mapping.write_text(
            f"# compiler: R8\n{KEEP_CLASSES[0]} -> renamed.Main:\n{KEEP_CLASSES[1]} -> {KEEP_CLASSES[1]}:",
            encoding="utf-8",
        )
        with self.assertRaisesRegex(ArtifactError, "unrenamed JNI class"):
            verify_apk(self.apk, self.mapping, java_only=True)


if __name__ == "__main__":
    unittest.main()
