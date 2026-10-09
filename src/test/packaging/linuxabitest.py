#!/usr/bin/env python3
"""Exercise ABI decisions without compiling or running the product."""

import json
import os
import pathlib
import subprocess
import sys
import tempfile
import unittest


HELPER = pathlib.Path(__file__).resolve().parents[3] / "packaging/linuxabicheck.py"


def versionInfo(requirements=(), definitions=()):
    lines = ["Version symbols section '.gnu.version' contains 1 entries:",
             "  000: 2 (GLIBC_9.99)"]
    if definitions:
        lines.append("Version definition section '.gnu.version_d' contains 1 entries:")
        lines.extend("  0x0010: Rev: 1 Flags: none Index: 2 Cnt: 1 Name: " + name for name in definitions)
    if requirements:
        lines.append("Version needs section '.gnu.version_r' contains 1 entries:")
        for provider, name in requirements:
            lines.extend(["  0x0000: Version: 1 File: {} Cnt: 1".format(provider),
                          "  0x0010: Name: {} Flags: none Version: 2".format(name)])
    return "\n".join(lines) + "\n"


class LinuxAbiTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="pmg-linux-abi-")
        self.addCleanup(self.temporary.cleanup)
        self.directory = pathlib.Path(self.temporary.name)
        self.root = self.directory / "package with spaces"
        self.tools = self.directory / "tools"
        self.tools.mkdir()
        self.records = {}
        self.addElf("bin/pointmatchguide", [("libc.so.6", "GLIBC_2.31")])
        mock = self.tools / "readelf"
        mock.write_text("""#!/usr/bin/env python3
import json, os, pathlib, sys
assert sys.argv[1:3] == ['--version-info', '--wide']
assert os.environ['LC_ALL'] == 'C'
key = str(pathlib.Path(sys.argv[-1]).relative_to(os.environ['ABI_FIXTURE_ROOT']))
records = json.loads(pathlib.Path(os.environ['ABI_FIXTURE_DATA']).read_text())
record = records[key]
if record.get('failure'):
    sys.exit(1)
print(record['output'], end='')
""")
        mock.chmod(0o755)

    def addElf(self, name, requirements=(), definitions=()):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b"fixture ELF\n")
        self.records[name] = {"output": versionInfo(requirements, definitions)}

    def runCheck(self, success=True, message=None):
        data = self.directory / "versions.json"
        data.write_text(json.dumps(self.records))
        environment = dict(os.environ, PATH=str(self.tools) + os.pathsep + os.environ["PATH"],
                           ABI_FIXTURE_ROOT=str(self.root), ABI_FIXTURE_DATA=str(data))
        result = subprocess.run([sys.executable, str(HELPER), str(self.root)],
                                capture_output=True, text=True, env=environment)
        if success:
            self.assertEqual(result.returncode, 0, result.stderr)
        else:
            self.assertNotEqual(result.returncode, 0, result.stdout)
            if message:
                self.assertIn(message, result.stderr)

    def testUbuntu20BoundaryAndBundledProviders(self):
        self.addElf("bin/pointmatchguide", [("libc.so.6", "GLIBC_2.31"),
                    ("libstdc++.so.6", "GLIBCXX_3.4.28"), ("libstdc++.so.6", "CXXABI_1.3.12"),
                    ("libgcc_s.so.1", "GCC_3.0")])
        self.addElf("bin/libstdc++.so.6", [("libc.so.6", "GLIBC_2.17")],
                    ["GLIBCXX_3.4.28", "CXXABI_1.3.12"])
        self.addElf("bin/libgcc_s.so.1", [("libc.so.6", "GLIBC_2.2.5")], ["GCC_3.0"])
        self.addElf("bin/plugins/platforms/libqxcb.so", [("libc.so.6", "GLIBC_2.9")])
        self.runCheck()

    def testNewerCppAbiCanComeFromPortableBundleProvider(self):
        self.addElf("bin/pointmatchguide", [("libstdc++.so.6", "GLIBCXX_3.4.29"),
                    ("libstdc++.so.6", "CXXABI_1.3.13")])
        self.addElf("bin/libstdc++.so.6", [("libc.so.6", "GLIBC_2.31")],
                    ["GLIBCXX_3.4.29", "CXXABI_1.3.13"])
        self.runCheck()

    def testUbuntu22RequirementsRejected(self):
        for name in ["GLIBC_2.32", "GLIBC_2.33", "GLIBC_2.34"]:
            with self.subTest(version=name):
                self.addElf("bin/pointmatchguide", [("libc.so.6", name)])
                self.runCheck(False, name)

    def testNestedQmlPluginCannotRaiseGlibcMinimum(self):
        self.addElf("bin/qml/QtQuick/Dialogs/libdialogplugin.so", [("libc.so.6", "GLIBC_2.34")])
        self.runCheck(False, "bin/qml/QtQuick/Dialogs/libdialogplugin.so")

    def testBundleRuntimeCannotRaiseGlibcMinimum(self):
        self.addElf("bin/libstdc++.so.6", [("libc.so.6", "GLIBC_2.34")], ["GLIBCXX_3.4.29"])
        self.runCheck(False, "bin/libstdc++.so.6")

    def testDefinitionsAndSymbolTablesAreNotRequirements(self):
        self.addElf("bin/pointmatchguide", [("libc.so.6", "GLIBC_2.31")], ["GLIBC_2.99"])
        self.addElf("bin/libicudata.so.73")
        self.runCheck()

    def testElfWithoutVersionSectionsIsAccepted(self):
        self.records["bin/pointmatchguide"]["output"] = "No version information found in this file.\n"
        self.runCheck()

    def testNonElfAssetsAreNotLibraries(self):
        (self.root / "bin/document.some").write_text("package resource\n")
        self.runCheck()

    def testReadelfFailureCannotPass(self):
        self.records["bin/pointmatchguide"]["failure"] = True
        self.runCheck(False, "无法读取 ELF 版本信息")

    def testSpecialGlibcRequirementsRejected(self):
        for name in ["GLIBC_PRIVATE", "GLIBC_ABI_DT_RELR"]:
            with self.subTest(version=name):
                self.addElf("bin/pointmatchguide", [("libc.so.6", name)])
                self.runCheck(False, name)

    def testMissingCppProviderOrDefinitionRejected(self):
        for name in ["GLIBCXX_3.4.29", "CXXABI_1.3.13"]:
            with self.subTest(version=name):
                self.addElf("bin/pointmatchguide", [("libstdc++.so.6", name)])
                self.runCheck(False, name)
                self.addElf("bin/libstdc++.so.6", definitions=["GLIBCXX_3.4.28", "CXXABI_1.3.12"])
                self.runCheck(False, name)
                (self.root / "bin/libstdc++.so.6").unlink()
                del self.records["bin/libstdc++.so.6"]

    def testCppNeedMustBeExportedNotMerelyRequiredByProvider(self):
        self.addElf("bin/pointmatchguide", [("libstdc++.so.6", "CXXABI_1.3.13")])
        self.addElf("bin/libstdc++.so.6", [("libstdc++.so.6", "CXXABI_1.3.13")], ["CXXABI_1.3.12"])
        self.runCheck(False, "CXXABI_1.3.13")

    def testMissingGccRuntimeVersionRejected(self):
        self.addElf("bin/pointmatchguide", [("libgcc_s.so.1", "GCC_9.0.0")])
        self.addElf("bin/libgcc_s.so.1", definitions=["GCC_3.0"])
        self.runCheck(False, "GCC_9.0.0")

    def testProviderCannotResolveOutsideBundle(self):
        external = self.directory / "libstdc++.so.6"
        external.write_bytes(b"external library\n")
        (self.root / "bin/libstdc++.so.6").symlink_to(external)
        self.runCheck(False, "越出发布目录")

    def testMissingApplicationRejected(self):
        (self.root / "bin/pointmatchguide").unlink()
        self.runCheck(False, "缺少普通主程序")


if __name__ == "__main__":
    unittest.main()
