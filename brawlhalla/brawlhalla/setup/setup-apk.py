"""Extract the player's unchanged ARM64 AIR APK, without version/hash pinning."""
import json
from pathlib import Path, PurePosixPath
import shutil
import sys
import xml.etree.ElementTree as ET
import zipfile


def output_path(root, name):
    path = PurePosixPath(name)
    if (path.is_absolute() or ".." in path.parts or "\\" in name
            or not path.parts or path.parts[0] not in ("assets", "lib")):
        raise ValueError("Unsafe APK output path: " + name)
    target = root.joinpath(*path.parts)
    target.resolve().relative_to(root)
    return target


def atomic_write(path, data):
    temporary = path.with_name(path.name + ".new")
    temporary.write_bytes(data)
    temporary.replace(path)


def prepare(root):
    root = root.resolve()
    apk = root / "base.apk"
    if not apk.is_file():
        raise ValueError("Copy your Brawlhalla Android APK to brawlhalla/base.apk first.")
    for name in ("cache", "data/obb", "dev"):
        (root / name).mkdir(parents=True, exist_ok=True)
    state_path = root / "cache/apk-setup.json"
    stat = apk.stat()
    identity = {"size": stat.st_size, "mtime_ns": stat.st_mtime_ns, "format": 1}
    previous = {}
    if state_path.is_file():
        try:
            previous = json.loads(state_path.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            pass
    outputs = previous.get("outputs", [])
    if (previous.get("apk") == identity and outputs
            and all(output_path(root, name).is_file() for name in outputs)):
        print("APK extraction is current.")
    else:
        outputs = []
        with zipfile.ZipFile(apk) as source:
            names = set(source.namelist())
            if "lib/arm64-v8a/libCore.so" not in names:
                raise ValueError("This APK does not contain the required ARM64 AIR core.")
            descriptor = ET.fromstring(source.read("assets/META-INF/AIR/application.xml"))
            namespace = descriptor.tag.rsplit("}", 1)[0] + "}"
            app_id = descriptor.findtext(namespace + "id")
            if app_id != "com.ubisoft.brawl.halla.platform.fighting.action.pvp":
                raise ValueError("The APK is not the Brawlhalla AIR application.")
            version = descriptor.findtext(namespace + "versionNumber", default="unknown")
            print("Preparing Brawlhalla", version)
            for entry in source.infolist():
                if entry.is_dir():
                    continue
                if entry.filename.startswith("assets/"):
                    name = entry.filename
                elif entry.filename.startswith("lib/arm64-v8a/"):
                    name = "lib/" + entry.filename[len("lib/arm64-v8a/"):]
                else:
                    continue
                target = output_path(root, name)
                target.parent.mkdir(parents=True, exist_ok=True)
                temporary = target.with_name(target.name + ".new")
                with source.open(entry) as data, temporary.open("wb") as out:
                    shutil.copyfileobj(data, out)
                temporary.replace(target)
                outputs.append(name)
        for name in set(previous.get("outputs", [])) - set(outputs):
            path = output_path(root, name)
            if path.is_file():
                path.unlink()
        atomic_write(state_path, (json.dumps({"apk": identity, "outputs": outputs}, indent=2) + "\n").encode())
        print("Extracted", len(outputs), "unchanged APK files.")
    # Some supplied APKs omit this Android NDK runtime despite depending on it.
    # Never replace a C++ runtime actually included by the current APK.
    cpp = root / "lib/libc++_shared.so"
    if "lib/libc++_shared.so" not in outputs:
        fallback = root / "runtime/libc++_shared.so"
        if not fallback.is_file():
            raise ValueError("APK omits libc++_shared.so. Supply the ARM64 Android NDK runtime in runtime/. See runtime/README.md.")
        with fallback.open("rb") as source:
            header = source.read(20)
        if (header[:6] != b"\x7fELF\x02\x01" or header[18:20] != b"\xb7\x00"):
            raise ValueError("Fallback libc++_shared.so must be an ARM64 Android ELF library.")
        shutil.copyfile(fallback, cpp)
    print("APK ready. Matching OBB files must be in data/obb/.")


if __name__ == "__main__":
    try:
        prepare(Path(sys.argv[1]))
    except (OSError, ValueError, KeyError, ET.ParseError, zipfile.BadZipFile) as error:
        print("Brawlhalla APK setup failed:", error, file=sys.stderr)
        sys.exit(1)
