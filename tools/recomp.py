#!/usr/bin/env python3
"""Recompile the boot program of your own PS2 disc into C++ for the engine.

  python3 tools/recomp.py --iso /path/to/disc.iso
  python3 tools/recomp.py --iso disc.iso --toml private/SLES-12345.toml   (Ghidra export)
  python3 tools/recomp.py --elf SLES_123.45
  python3 tools/recomp.py --iso disc.iso --prepare-private   (only fill private/ for a private CI build)

Output goes to Engine/generated/, which git ignores: it is derived from the game's code and must
stay on your machine or in a private repository.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SECTOR = 2048


class Failure(Exception):
    pass


# ---- Disc -----------------------------------------------------------------------------------

class Disc:
    """Just enough ISO 9660 to read SYSTEM.CNF and the boot program."""

    def __init__(self, path):
        self.file = open(path, "rb")
        for self.stride, self.offset in ((2048, 0), (2352, 24), (2352, 16)):
            pvd = self.read(16, SECTOR, strict=False)
            if pvd[1:6] == b"CD001":
                self.root = struct.unpack_from("<I", pvd, 158)[0], struct.unpack_from("<I", pvd, 166)[0]
                return
        raise Failure("Bukan image disc ISO 9660. CHD/CSO harus diubah ke ISO dulu.")

    def read(self, lba, size, strict=True):
        out = b""
        while len(out) < size:
            self.file.seek((lba + len(out) // SECTOR) * self.stride + self.offset)
            chunk = self.file.read(min(SECTOR, size - len(out)))
            if not chunk:
                break
            out += chunk
        if strict and len(out) != size:
            raise Failure("Image disc terpotong.")
        return out

    def find(self, path):
        extent = self.root
        for part in path.upper().split("/"):
            data, pos, found = self.read(*extent), 0, None
            while pos + 33 < len(data):
                length = data[pos]
                if not length:
                    pos = (pos // SECTOR + 1) * SECTOR
                    continue
                name = data[pos + 33:pos + 33 + data[pos + 32]].decode("latin-1").split(";")[0].rstrip(".")
                if name.upper() == part:
                    found = struct.unpack_from("<I", data, pos + 2)[0], struct.unpack_from("<I", data, pos + 10)[0]
                pos += length
            if not found:
                raise Failure(f"{path} tidak ada di disc.")
            extent = found
        return self.read(*extent)


def boot_program(iso):
    disc = Disc(iso)
    config = disc.find("SYSTEM.CNF").decode("latin-1")
    match = re.search(r"BOOT2\s*=\s*cdrom0:[\\/]*([^;\s]+)", config, re.I)
    if not match:
        raise Failure("SYSTEM.CNF tidak memuat BOOT2: ini bukan disc PS2.")
    name = match.group(1).replace("\\", "/")
    return name.split("/")[-1], disc.find(name)


# ---- Tools ----------------------------------------------------------------------------------

def run(command, **kwargs):
    print("+", " ".join(str(c) for c in command), flush=True)
    if subprocess.run([str(c) for c in command], **kwargs).returncode != 0:
        raise Failure(f"Perintah gagal: {command[0]}")


def recompiler_tools():
    upstream = ROOT / "third_party" / "PS2Recomp"
    if not (upstream / ".port-stamp").exists():
        run(["bash", ROOT / "tools" / "fetch_upstream.sh"])
    build = ROOT / "build" / "recompiler"

    def locate(name):
        for path in build.glob(f"**/{name}{'.exe' if os.name == 'nt' else ''}"):
            if path.is_file():
                return path
        return None

    if not (locate("ps2_recomp") and locate("ps2_analyzer")):
        generator = ["-G", "Ninja"] if shutil.which("ninja") else []
        run(["cmake", "-S", upstream, "-B", build, *generator, "-DCMAKE_BUILD_TYPE=Release",
             "-DPS2X_BUILD_RUNTIME=OFF", "-DPS2X_BUILD_TEST=OFF", "-DPS2X_BUILD_STUDIO=OFF"])
        run(["cmake", "--build", build, "--config", "Release", "--parallel"])
    return locate("ps2_analyzer"), locate("ps2_recomp")


def set_general(text, key, value):
    """Replace or add one key inside [general], leaving the rest of the TOML untouched."""
    head, marker, rest = text.partition("[general]")
    if not marker:
        raise Failure("TOML tidak memuat bagian [general].")
    end = re.search(r"^\[", rest, re.M)
    section, tail = (rest[:end.start()], rest[end.start():]) if end else (rest, "")
    line = f"{key} = {json.dumps(value)}"
    section, count = re.subn(rf"^{key}\s*=.*$", lambda _: line, section, flags=re.M)
    if not count:
        section = f"\n{line}{section}"
    return head + marker + section + tail


def c_string(text):
    return json.dumps(text, ensure_ascii=False)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--iso", type=Path)
    source.add_argument("--elf", type=Path)
    parser.add_argument("--toml", type=Path, help="config dari ExportPS2Functions.java (Ghidra); disarankan")
    parser.add_argument("--csv", type=Path, help="peta fungsi CSV dari Ghidra")
    parser.add_argument("--title", help="judul yang tampil di launcher")
    parser.add_argument("--prepare-private", action="store_true", help="isi private/ lalu berhenti, tanpa rekompilasi")
    parser.add_argument("--out", type=Path, default=ROOT / "Engine" / "generated")
    args = parser.parse_args()

    if args.iso:
        name, elf = boot_program(args.iso)
    else:
        name, elf = args.elf.name, args.elf.read_bytes()
    if elf[:4] != b"\x7fELF" or struct.unpack_from("<H", elf, 18)[0] != 8:
        raise Failure("Program boot bukan ELF MIPS PS2.")
    serial = name.upper().replace("_", "-").replace(".", "")
    digest = hashlib.sha256(elf).hexdigest()
    print(f"Program boot {name} ({len(elf):,} byte), sha256 {digest}")

    if args.prepare_private:
        private = ROOT / "private"
        private.mkdir(exist_ok=True)
        (private / "boot.elf").write_bytes(elf)
        (private / "name.txt").write_text(name + "\n", encoding="utf-8")
        if args.title:
            (private / "title.txt").write_text(args.title + "\n", encoding="utf-8")
        for source, target in ((args.toml, "game.toml"), (args.csv, "game.csv")):
            if source and source.resolve() != (private / target).resolve():
                shutil.copyfile(source, private / target)
        print(f"Siap di {private}. Simpan hanya di repo PRIVAT.")
        return

    analyzer, recompiler = recompiler_tools()
    work = ROOT / "work" / serial
    work.mkdir(parents=True, exist_ok=True)
    elf_path = work / name
    elf_path.write_bytes(elf)

    config = work / "config.toml"
    if args.toml:
        text = args.toml.read_text(encoding="utf-8")
    else:
        print("Tanpa peta Ghidra: memakai analyzer otomatis (cukup untuk percobaan awal).")
        run([analyzer, elf_path, config])
        text = config.read_text(encoding="utf-8")
    output = work / "output"
    shutil.rmtree(output, ignore_errors=True)
    text = set_general(text, "input", elf_path.as_posix())
    text = set_general(text, "output", output.as_posix())
    if args.csv:
        text = set_general(text, "ghidra_output", args.csv.resolve().as_posix())
    config.write_text(text, encoding="utf-8")
    run([recompiler, config], cwd=work)

    sources = sorted(output.glob("*.cpp"))
    if not (output / "register_functions.cpp").exists() or len(sources) < 2:
        raise Failure("Recompiler tidak menghasilkan kode.")
    functions = len(sources) - 1
    (output / "port_identity.cpp").write_text(
        '#include "port_engine.h"\n'
        "const port_identity *port_engine_identity()\n{\n"
        f"    static const port_identity identity{{true, {c_string(args.title or serial)}, {c_string(serial)}, "
        f"{c_string(name)}, {c_string(digest)}, {functions}u}};\n"
        "    return &identity;\n}\n", encoding="utf-8")

    # Copy only what changed, so an incremental engine build stays incremental.
    args.out.mkdir(parents=True, exist_ok=True)
    fresh = {p.name: p for p in output.iterdir() if p.suffix in (".cpp", ".h")}
    for stale in args.out.iterdir():
        if stale.suffix in (".cpp", ".h") and stale.name not in fresh:
            stale.unlink()
    changed = 0
    for path in fresh.values():
        target = args.out / path.name
        if not target.exists() or target.read_bytes() != path.read_bytes():
            shutil.copyfile(path, target)
            changed += 1
    print(f"Selesai: {functions} file fungsi, {changed} berubah, di {args.out}")


if __name__ == "__main__":
    try:
        main()
    except (Failure, OSError) as error:
        sys.exit(f"GAGAL: {error}")
