#!/usr/bin/env python3
"""Check staged ELF requirements against Ubuntu 20.04 and bundled C++ runtimes."""

import argparse
import os
import pathlib
import re
import subprocess
import sys


def readVersions(path):
    environment = dict(os.environ, LC_ALL="C")
    try:
        result = subprocess.run(
            ["readelf", "--version-info", "--wide", str(path)],
            check=True, capture_output=True, text=True, env=environment,
        )
    except (OSError, subprocess.CalledProcessError) as error:
        raise ValueError("无法读取 ELF 版本信息：{}".format(path)) from error

    section = None
    provider = None
    requirements = []
    definitions = set()
    for line in result.stdout.splitlines():
        stripped = line.strip()
        if stripped.startswith("Version needs section "):
            section = "needs"
            provider = None
        elif stripped.startswith("Version definition section "):
            section = "definitions"
        elif stripped.startswith("Version symbols section "):
            section = None
        if section == "needs":
            match = re.search(r"\bFile:\s+(\S+)\s+Cnt:", line)
            if match:
                provider = match.group(1)
            match = re.search(r"\bName:\s+(\S+)", line)
            if match:
                if not provider:
                    raise ValueError("ELF 版本需求缺少提供库：{}".format(path))
                requirements.append((provider, match.group(1)))
        elif section == "definitions":
            match = re.search(r"\bName:\s+(\S+)", line)
            if match:
                definitions.add(match.group(1))
    return requirements, definitions


def checkBundle(root):
    executable = root / "bin/pointmatchguide"
    if not executable.is_file() or executable.is_symlink():
        raise ValueError("发布目录缺少普通主程序文件：bin/pointmatchguide。")
    files = sorted(path for path in root.rglob("*")
                   if path.is_file() and (path.name == "pointmatchguide"
                                          or path.name.endswith(".so") or ".so." in path.name))
    versions = {}
    for path in files:
        if root not in path.resolve().parents:
            raise ValueError("ELF 文件链接越出发布目录：{}".format(path.relative_to(root)))
        versions[path] = readVersions(path)

    for path, (requirements, _) in versions.items():
        for provider, name in requirements:
            if name.startswith("GLIBC_"):
                match = re.fullmatch(r"GLIBC_(\d+(?:\.\d+)+)", name)
                if not match:
                    raise ValueError("{} 依赖不支持的 GLIBC 版本：{}。".format(path.relative_to(root), name))
                numeric = list(map(int, match.group(1).split(".")))
                while len(numeric) > 1 and numeric[-1] == 0:
                    numeric.pop()
                if tuple(numeric) > (2, 31):
                    raise ValueError("{} 要求 {}，高于 Ubuntu 20.04 的 GLIBC_2.31。".format(path.relative_to(root), name))
            elif name.startswith(("GLIBCXX_", "CXXABI_", "GCC_")):
                expected = "libgcc_s.so.1" if name.startswith("GCC_") else "libstdc++.so.6"
                if provider != expected:
                    raise ValueError("{} 的 {} 提供库异常：{}。".format(path.relative_to(root), name, provider))
                runtime = root / "bin" / expected
                if runtime not in versions or name not in versions[runtime][1]:
                    raise ValueError("{} 要求 {}，包内 {} 未提供该版本。".format(path.relative_to(root), name, expected))
    return len(files)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=pathlib.Path, help="Staged package root containing bin/pointmatchguide")
    arguments = parser.parse_args()
    try:
        count = checkBundle(arguments.root.resolve())
    except ValueError as error:
        print("错误：{}".format(error), file=sys.stderr)
        return 1
    print("Ubuntu 20.04 ABI 检查通过（{} 个 ELF 文件，GLIBC 不高于 2.31）。".format(count))
    return 0


if __name__ == "__main__":
    sys.exit(main())
