#!/usr/bin/env python3
"""Safety checks.

  check.py repo          refuse tracked files that look like game data or recompiled game code
  check.py ipa FILE      confirm an IPA is an arm64 iOS app and carries no disc files
"""
import plistlib
import re
import struct
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LIMIT = 5 * 1024 * 1024
# A recompiled function or its declaration, or the table of an overlay.
RECOMPILED = re.compile(rb"void \w+_0x[0-9a-f]+\(uint8_t|ps2_recompiled_functions\.h|port_overlays::add\(\{|_functions\.h\"")


def game_data(name, head, size, disc_sector):
    """Why these bytes look like game data, or None."""
    if head[:4] == b"\x7fELF" and struct.unpack_from("<H", head, 18)[0] == 8:
        return "program MIPS (ELF atau modul IRX)"
    if head[:4] == b"MWo3":
        return "overlay program"
    if disc_sector[1:6] == b"CD001":
        return "image disc"
    if head.startswith(b"Sony PS2 Memory Card Format"):
        return "image memory card"
    if name.upper().endswith("SYSTEM.CNF"):
        return "SYSTEM.CNF dari disc"
    if size > LIMIT and not name.endswith("/Assets.car"):  # Xcode's own catalogue, mostly the icon
        return f"file {size // 1048576} MB"
    return None


def check_repo():
    names = subprocess.run(["git", "ls-files", "-z"], cwd=ROOT, check=True, capture_output=True).stdout.split(b"\0")
    problems = []
    for raw in filter(None, names):
        path = ROOT / raw.decode()
        if not path.is_file():
            continue
        with path.open("rb") as file:
            head = file.read(4096)
            file.seek(16 * 2048)
            sector = file.read(8)
        reason = game_data(path.name, head.ljust(32, b"\0"), path.stat().st_size, sector)
        if path.suffix in (".cpp", ".h") and RECOMPILED.search(head):
            reason = "kode hasil rekompilasi"
        if reason:
            problems.append(f"{path.relative_to(ROOT)}: {reason}")
    if problems:
        sys.exit("Data game tidak boleh ada di repo ini:\n  " + "\n  ".join(problems))
    print("Repo bersih dari data game.")


def check_macho(name, data, wanted):
    """wanted: 2 for an executable, 6 for a library."""
    magic, cpu, _, kind, count, _, _, _ = struct.unpack_from("<8I", data)
    if (magic, cpu, kind) != (0xFEEDFACF, 0x0100000C, wanted):
        sys.exit(f"{name} bukan Mach-O arm64 yang diharapkan.")
    platforms, offset = set(), 32
    for _ in range(count):
        command, size = struct.unpack_from("<2I", data, offset)
        if command == 0x32:  # LC_BUILD_VERSION
            platforms.add(struct.unpack_from("<I", data, offset + 8)[0])
        offset += size
    if platforms != {2}:
        sys.exit(f"{name} bukan build perangkat iOS.")


def check_ipa(path):
    with zipfile.ZipFile(path) as archive:
        plists = [n for n in archive.namelist() if n.count("/") == 2 and n.endswith(".app/Info.plist")]
        if len(plists) != 1:
            sys.exit("IPA harus memuat tepat satu aplikasi.")
        app = plists[0].rsplit("/", 1)[0]
        info = plistlib.loads(archive.read(plists[0]))
        binary = f"{app}/{info['CFBundleExecutable']}"
        engine = f"{app}/Frameworks/PortEngine.framework/PortEngine"
        if engine not in archive.namelist():
            sys.exit("IPA tidak memuat PortEngine.framework.")
        data = archive.read(binary)
        check_macho(binary, data, 2)
        library = archive.read(engine)
        check_macho(engine, library, 6)
        for name in archive.namelist():
            if name in (binary, engine) or name.endswith("/"):
                continue
            with archive.open(name) as file:
                content = file.read(17 * 2048)
            reason = game_data(name, content[:4096].ljust(32, b"\0"), archive.getinfo(name).file_size, content[16 * 2048:16 * 2048 + 8])
            if reason:
                sys.exit(f"IPA memuat data game: {name}: {reason}")
    print(f"IPA valid: {info['CFBundleIdentifier']} {info['CFBundleShortVersionString']}, iOS {info['MinimumOSVersion']}+, "
          f"executable {len(data) / 1048576:.1f} MB, engine {len(library) / 1048576:.1f} MB")


if __name__ == "__main__":
    if sys.argv[1:] == ["repo"]:
        check_repo()
    elif len(sys.argv) == 3 and sys.argv[1] == "ipa":
        check_ipa(sys.argv[2])
    else:
        sys.exit(__doc__)
