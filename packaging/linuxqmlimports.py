#!/usr/bin/env python3
"""Deploy qmlimportscanner's runtime module closure from one selected Qt installation."""

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

# These types are registered by the executable and have no SDK module directory.
RUNTIME_MODULES = {"PointMatch.Window", "PointMatch.Document", "PointMatch.Clipboard"}
REQUIRED_MODULES = {"QtQuick", "QtQuick.Controls", "QtQuick.Controls.Basic", "QtQuick.Dialogs",
                    "QtQuick.Layouts", "QtQuick.Shapes"}
DEVELOPMENT_SUFFIXES = (".debug", ".pdb", ".a", ".prl", ".qmltypes", ".h", ".cpp")


def inside(path: Path, root: Path) -> bool:
    return path == root or root in path.parents


def deploy(args):
    prefix = Path(args.qt_prefix).resolve(strict=True)
    qml_root = Path(args.qt_qml).resolve(strict=True)
    destination = Path(args.destination).resolve()
    scanner = Path(args.scanner).resolve(strict=True)
    if not inside(scanner, prefix) or not inside(qml_root, prefix):
        raise ValueError("QML scanner 和模块必须属于选择的 Qt 安装")
    controls_qmldir = qml_root / "QtQuick/Controls/qmldir"
    optional_styles = set()
    if controls_qmldir.is_file():
        optional_styles.update(re.findall(
            r"^\s*optional\s+import\s+(QtQuick\.Controls\.[\w.]+)\b",
            controls_qmldir.read_text(encoding="utf-8"), re.MULTILINE))
    modules = {}
    direct = set()
    environment = os.environ.copy()
    for name in ("QML_IMPORT_PATH", "QML2_IMPORT_PATH", "QT_PLUGIN_PATH", "QT_QPA_PLATFORM_PLUGIN_PATH", "LD_LIBRARY_PATH"):
        environment.pop(name, None)
    for source_root in args.qml_root:
        source = Path(source_root).resolve(strict=True)
        for file in source.rglob("*.qml"):
            direct.update(re.findall(r"^\s*import\s+([\w]+(?:\.[\w]+)*)", file.read_text(encoding="utf-8"), re.MULTILINE))
        result = subprocess.run([str(scanner), "-rootPath", str(source), "-importPath", str(qml_root)],
                                capture_output=True, text=True, env=environment, check=False)
        if result.returncode:
            raise ValueError(f"QML import 扫描失败：{result.stderr.strip()}")
        records = json.loads(result.stdout)
        if not isinstance(records, list) or any(not isinstance(record, dict) for record in records):
            raise ValueError("QML import 扫描器返回无效 JSON")
        for record in records:
            if record.get("type") in ("directory", "javascript"):
                continue  # Product directory and script imports are compiled into workflow.qrc.
            if record.get("type") != "module" or not isinstance(record.get("name"), str):
                raise ValueError("QML import 扫描器返回无效模块记录")
            name = record["name"]
            if name in RUNTIME_MODULES:
                continue
            if not record.get("path"):
                if name in optional_styles and name not in direct:
                    continue  # Qt Controls declares these optional native styles in qmldir.
                raise ValueError(f"QML 模块未解析：{name}")
            module = Path(record["path"]).resolve(strict=True)
            if not inside(module, qml_root) or not (module / "qmldir").is_file():
                raise ValueError(f"QML 模块不属于选择的 Qt 安装或缺少 qmldir：{name}")
            relative = module.relative_to(qml_root)
            if record.get("relativePath") and Path(record["relativePath"]) != relative:
                raise ValueError(f"QML 模块相对路径不一致：{name}")
            for plugin in record.get("plugin", "").split():
                if not (module / f"lib{plugin}.so").is_file():
                    raise ValueError(f"QML 插件不存在：{name} / {plugin}")
            modules[name] = module
    missing = (direct | REQUIRED_MODULES) - modules.keys() - RUNTIME_MODULES
    if missing:
        raise ValueError("缺少实际使用的 QML 模块：" + ", ".join(sorted(missing)))
    for module in sorted(set(modules.values())):
        for current, directories, files in os.walk(module, followlinks=True):
            current = Path(current)
            # Each module is copied once; unrelated QtQuick child modules stay out of the package.
            for directory in directories:
                resolved = (current / directory).resolve(strict=True)
                if not inside(resolved, prefix):
                    raise ValueError(f"QML 目录链接越出 Qt 安装：{current / directory}")
                if resolved in {parent.resolve(strict=True) for parent in (current, *current.parents)}:
                    raise ValueError(f"QML 目录链接循环：{current / directory}")
            directories[:] = [name for name in directories if not (current / name / "qmldir").is_file()]
            for name in files:
                if name.endswith(DEVELOPMENT_SUFFIXES):
                    continue
                source = current / name
                if not inside(source.resolve(strict=True), prefix):
                    raise ValueError(f"QML 文件链接越出 Qt 安装：{source}")
                target = destination / source.relative_to(qml_root)
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(source, target, follow_symlinks=True)
    print(f"   已部署 {len(modules)} 个 QML 模块（含 Basic 与 Quick Dialogs）")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--scanner", required=True)
    parser.add_argument("--qt-prefix", required=True)
    parser.add_argument("--qt-qml", required=True)
    parser.add_argument("--qml-root", action="append", required=True)
    parser.add_argument("--destination", required=True)
    args = parser.parse_args()
    try:
        deploy(args)
    except (OSError, ValueError, TypeError, AttributeError) as error:
        print(f"错误：{error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
