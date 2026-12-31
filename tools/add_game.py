#!/usr/bin/env python3
"""Puts an engine with game code, built by tools/build_game_linux.sh, into a launcher IPA.

  tools/add_game.py NarutoUN5-launcher.ipa build/ios-linux/PortEngine.framework NarutoUN5-pribadi.ipa

The result holds code from your own disc. Keep it to yourself. SideStore signs it on install.
"""
import struct
import subprocess
import sys
import zipfile
from pathlib import Path

ENGINE = "/Frameworks/PortEngine.framework/"


def symbols(data):
    """(exported, imported) names of a Mach-O library."""
    count, offset = struct.unpack_from("<I", data, 16)[0], 32
    exported, imported = set(), set()
    for _ in range(count):
        command, size = struct.unpack_from("<2I", data, offset)
        if command == 2:  # LC_SYMTAB
            table, entries, strings, _ = struct.unpack_from("<4I", data, offset + 8)
            for i in range(entries):
                name, kind = struct.unpack_from("<IB", data, table + i * 16)
                if kind & 0xE0 or not kind & 1 or kind & 0x10:  # debugging, local or private
                    continue
                name = data[strings + name:data.index(b"\0", strings + name)].decode()
                (exported if kind & 0x0E else imported).add(name)
        offset += size
    return exported, imported


def main():
    launcher, framework, output = map(Path, sys.argv[1:])
    engine = (framework / "PortEngine").read_bytes()
    with zipfile.ZipFile(launcher) as source:
        old = [name for name in source.namelist() if name.endswith(ENGINE + "PortEngine")]
        if len(old) != 1:
            sys.exit("Launcher ini tidak memakai PortEngine.framework. Pakai rilis yang lebih baru.")
        (wanted, known), (exported, imported) = symbols(source.read(old[0])), symbols(engine)
        missing = sorted(name for name in wanted - exported if name.startswith("_port_"))
        if missing:
            sys.exit("Engine tidak punya fungsi yang dibutuhkan launcher: " + ", ".join(missing))
        for name in sorted(imported - known):
            print("Belum dipakai engine launcher, pastikan ada di iOS 17:", name)
        with zipfile.ZipFile(output, "w", zipfile.ZIP_DEFLATED) as target:
            for item in source.infolist():
                target.writestr(item, engine if item.filename == old[0] else source.read(item))
    subprocess.run([sys.executable, Path(__file__).with_name("check.py"), "ipa", output], check=True)
    print(f"IPA: {output}. Berisi kode game, jangan dibagikan.")


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main()
