#!/usr/bin/env python3
"""Recompile the boot program of your own PS2 disc into C++ for the engine.

  python3 tools/recomp.py --iso /path/to/disc.iso
  python3 tools/recomp.py --iso disc.iso --toml private/SLES-12345.toml   (Ghidra export)
  python3 tools/recomp.py --elf SLES_123.45
  python3 tools/recomp.py --iso disc.iso --prepare-private   (only fill private/ for a private CI build)

Overlays (programs the game loads over each other while it runs) are found on the disc and
recompiled too. With --elf, name them with --overlay.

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

import codemap

ROOT = Path(__file__).resolve().parent.parent
SECTOR = 2048
OVERLAY_MAGIC = b"MWo3"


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

    def files(self, extent=None, prefix="", depth=0):
        """Yields (path, lba, size) for every file."""
        data, pos = self.read(*(extent or self.root)), 0
        while pos + 33 < len(data):
            length = data[pos]
            if not length:
                pos = (pos // SECTOR + 1) * SECTOR
                continue
            raw = data[pos + 33:pos + 33 + data[pos + 32]]
            place = struct.unpack_from("<I", data, pos + 2)[0], struct.unpack_from("<I", data, pos + 10)[0]
            if raw not in (b"\0", b"\1"):
                name = prefix + raw.decode("latin-1").split(";")[0].rstrip(".")
                if data[pos + 25] & 2:
                    if depth < 8:
                        yield from self.files(place, name + "/", depth + 1)
                else:
                    yield name, *place
            pos += length


def disc_overlays(iso):
    """Metrowerks overlays on the disc that hold code: {name: bytes}."""
    disc, found = Disc(iso), {}
    for path, lba, size in disc.files():
        if 64 < size <= 32 * 1024 * 1024 and disc.read(lba, 4) == OVERLAY_MAGIC:
            data = disc.read(lba, size)
            if has_code(data):
                found[Path(path).name] = data
    return found


def has_code(overlay):
    if overlay[:4] != OVERLAY_MAGIC:
        raise Failure("Overlay harus berformat Metrowerks (MWo3).")
    image = codemap.Image(struct.unpack_from("<I", overlay, 8)[0], overlay)
    start, end = codemap.overlay_ranges(image)[0]
    return end > start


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
    # Always: a patch in Engine/patches may have changed the recompiler since. Takes a second when none did.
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


def add_entry_points(text, addresses):
    """Adds addresses to entry_points, which the analyzer may already have started."""
    lines = "".join(f'  "0x{a:08X}",\n' for a in addresses)
    if re.search(r"^entry_points\s*=\s*\[", text, re.M):
        return re.sub(r"^entry_points\s*=\s*\[", lambda m: m.group(0) + "\n" + lines, text, count=1, flags=re.M)
    return text.replace("[general]", f"[general]\nentry_points = [\n{lines}]", 1)


# Accessors too short for the analyzer's signatures. Their own code reads the library's private state, which the
# engine's version of the library never fills in: without these a film never ends.
SMALL_STUBS = {
    "sceMpegIsEnd": ("sceMpegReset", (0x8C830040, 0x03E00008, 0x8C620000)),
    "sceMpegIsRefBuffEmpty": ("sceMpegReset", (0x8C830040, 0x8C620004, 0x03E00008, 0x2C420001)),
}


def add_small_stubs(text, image):
    """Names SMALL_STUBS in the stubs list when their exact code follows the neighbour the analyzer did find."""
    for name, (neighbour, words) in SMALL_STUBS.items():
        found = re.search(rf'"{neighbour}@0x([0-9A-Fa-f]+)"', text)
        if not found or f'"{name}@' in text:
            continue
        near = int(found.group(1), 16) - image.base
        window = image.data[near:near + 0x200]
        code = struct.pack(f"<{len(words)}I", *words)
        places = [at for at in range(0, len(window), 8) if window.startswith(code, at)]
        if len(places) == 1:
            entry = f'"{name}@0x{image.base + near + places[0]:08X}"'
            text = text.replace(found.group(0), f"{found.group(0)},\n  {entry}", 1)
    return text


# The engine's stand-ins for these only pretend to play: a film with sound waits for them forever. Their own code
# asks the sound driver from the disc, which runs on the emulated IOP.
DISC_DRIVER_CALLS = ("sceSdRemoteInit", "sceSdRemote", "sceSdTransToIOP")

# The engine takes these for float functions. The compiler of the PS2 passes a double in an integer register and
# computes with it in software, so the game must run its own copy or it gets a number it never asked for.
DOUBLE_FUNCTIONS = ("acos", "asin", "atan", "atan2", "ceil", "cos", "exp", "fabs", "floor", "fmod", "log", "log10",
                    "pow", "sin", "sqrt", "tan")


def drop_wrong_stubs(text):
    """Takes out of the stubs list what the game's own code does better."""
    return re.sub(rf'^  "(?:{"|".join(DISC_DRIVER_CALLS + DOUBLE_FUNCTIONS)})@0x[0-9A-Fa-f]+",?\r?\n', "", text, flags=re.M)


def boot_segment(elf):
    """(image, entry); image is None when real section headers already tell code from data."""
    header = struct.unpack_from("<HHIIIIIHHHHHH", elf, 16)
    entry, programs, sections = header[3], header[4], header[5]
    program_size, program_count, section_size, section_count = header[8], header[9], header[10], header[11]
    for index in range(section_count):
        name, kind, flags, address = struct.unpack_from("<4I", elf, sections + index * section_size)
        if name and kind == 1 and flags & 4 and address:             # strippers leave nameless copies of the segments
            return None, entry
    for index in range(program_count):
        kind, offset, address, _, size = struct.unpack_from("<5I", elf, programs + index * program_size)
        if kind == 1 and address <= entry < address + size:
            return codemap.Image(address, elf[offset:offset + size]), entry
    raise Failure("Titik masuk program boot berada di luar isinya.")


ENTRY = re.compile(r"g_ps2RecompiledFunctionTable\[(\d+)u?\] = (\w+);")


def function_table(output):
    """Parses register_functions.cpp: (base, end, {slot: function})."""
    text = (output / "register_functions.cpp").read_text(encoding="utf-8")
    base = int(re.search(r"TableBase = (0x[0-9a-f]+)u", text).group(1), 16)
    end = int(re.search(r"TableEnd = (0x[0-9a-f]+)u", text).group(1), 16)
    return base, end, {int(slot): name for slot, name in ENTRY.findall(text)}


def table_rows(entries):
    return "".join(f"    {{{slot}u, {name}}},\n" for slot, name in entries.items())


def write_main_table(output, overlays):
    """A constant list compiles in seconds; the generated constructor with one statement per entry does not.

    It also adds the overlays: the engine is a static library, and a linker drops files nothing refers to.
    """
    base, end, entries = function_table(output)
    (output / "register_functions.cpp").write_text(
        '#include "ps2_runtime.h"\n#include <ps2_recompiled_functions.h>\n#include <ps2_recompiled_stubs.h>\n\n'
        f"extern const uint32_t g_ps2RecompiledFunctionTableBase = {base:#x}u;\n"
        f"extern const uint32_t g_ps2RecompiledFunctionTableEnd = {end:#x}u;\n"
        f"extern const uint32_t g_ps2RecompiledFunctionTableSlotCount = {(end - base) >> 2}u;\n"
        f"PS2Runtime::RecompiledFunction g_ps2RecompiledFunctionTable[{max(1, (end - base) >> 2)}u] = {{}};\n\n"
        + "".join(f"namespace {tag}_overlay {{ bool add(); }}\n" for tag in overlays) +
        "namespace {\nstruct Entry { uint32_t slot; PS2Runtime::RecompiledFunction function; };\n"
        f"const Entry kEntries[] = {{\n{table_rows(entries)}}};\n"
        "const bool g_filled = [] {\n    for (const Entry &entry : kEntries)\n"
        "        g_ps2RecompiledFunctionTable[entry.slot] = entry.function;\n"
        + "".join(f"    if (!{tag}_overlay::add())\n        return false;\n" for tag in overlays) +
        "    return true;\n}();\n}\n",
        encoding="utf-8")


def adopt_overlay(source, target, tag, image):
    """Moves one overlay's code next to the boot program's. Overlays share addresses, so names need a prefix."""
    base, end, entries = function_table(source)
    names = set()
    for header in ("ps2_recompiled_functions.h", "ps2_recompiled_stubs.h"):
        names |= set(re.findall(r"^void (\w+)\(", (source / header).read_text(encoding="utf-8"), re.M))
    word = re.compile(r"\b\w+_0x[0-9a-f]+\b")

    def rename(text):
        text = word.sub(lambda m: f"{tag}_{m.group(0)}" if m.group(0) in names else m.group(0), text)
        return re.sub(r"\bps2_recompiled_(functions|stubs)\.h", rf"{tag}_\1.h", text) \
            .replace("PS2_RECOMPILED_FUNCTIONS_H", f"{tag.upper()}_FUNCTIONS_H")

    count = 0
    for path in source.iterdir():
        if path.name == "register_functions.cpp" or path.suffix not in (".cpp", ".h"):
            continue
        name = path.name.replace("ps2_recompiled_", "") if path.suffix == ".h" else path.name
        (target / f"{tag}_{name}").write_text(rename(path.read_text(encoding="utf-8")), encoding="utf-8")
        count += path.suffix == ".cpp"
    unlisted = {name for name in entries.values()} - names
    if unlisted:
        raise Failure(f"Overlay {tag}: fungsi tanpa deklarasi: {sorted(unlisted)[:3]}")
    identifier = struct.unpack_from("<I", image.data, 4)[0]
    slots = (end - base) >> 2
    (target / f"{tag}_register.cpp").write_text(
        f'#include "ps2_runtime.h"\n#include "port_overlays.h"\n#include "{tag}_functions.h"\n#include "{tag}_stubs.h"\n\n'
        f"namespace {tag}_overlay {{\n"
        f"static port_overlays::Function table[{slots}u];\n"
        f"static const port_overlays::Entry entries[] = {{\n"
        + "".join(f"    {{{slot}u, {tag}_{name}}},\n" for slot, name in entries.items()) +
        "};\nbool add()\n{\n    return port_overlays::add({"
        f"{image.base:#x}u, {identifier}u, {base:#x}u, {slots}u, table}}, entries, sizeof(entries) / sizeof(entries[0]));\n}}\n}}\n",
        encoding="utf-8")
    return count


def c_string(text):
    return json.dumps(text, ensure_ascii=False)


def recompile(tools, work, name, elf, image, ranges, entry, references, toml=None, csv=None):
    """Runs the analyzer and the recompiler on one program; returns the folder with its C++."""
    analyzer, recompiler = tools
    work.mkdir(parents=True, exist_ok=True)
    program = work / name
    if image:
        print(f"{name}: kode di " + ", ".join(f"{start:#x}-{end:#x}" for start, end in ranges))
        elf = codemap.write_elf(image, ranges, entry)
    program.write_bytes(elf)

    config = work / "config.toml"
    if toml:
        text = toml.read_text(encoding="utf-8")
    else:
        run([analyzer, program, config], stdout=log(work, "analyzer"), stderr=subprocess.STDOUT)
        text = config.read_text(encoding="utf-8")
    output = work / "output"
    shutil.rmtree(output, ignore_errors=True)
    text = set_general(text, "input", program.as_posix())
    text = set_general(text, "output", output.as_posix())
    if csv:
        text = set_general(text, "ghidra_output", csv.resolve().as_posix())
    if image:
        text = drop_wrong_stubs(add_small_stubs(text, image))
        text = add_entry_points(text, codemap.function_pointers(image, ranges, *references))
    config.write_text(text, encoding="utf-8")
    run([recompiler, config], cwd=work, stdout=log(work, "recompiler"), stderr=subprocess.STDOUT)
    report = (work / "recompiler.log").read_text(encoding="utf-8", errors="replace")
    unhandled = report.count("[error] unhandled-instruction")
    if unhandled:
        print(f"PERINGATAN {name}: {unhandled} instruksi tidak dikenali, lihat {work / 'recompiler.log'}")
    if not (output / "register_functions.cpp").exists():
        raise Failure(f"Recompiler tidak menghasilkan kode untuk {name}.")
    return output


def log(work, name):
    return (work / f"{name}.log").open("wb")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--iso", type=Path)
    source.add_argument("--elf", type=Path)
    parser.add_argument("--toml", type=Path, help="config dari ExportPS2Functions.java (Ghidra); disarankan")
    parser.add_argument("--csv", type=Path, help="peta fungsi CSV dari Ghidra")
    parser.add_argument("--overlay", type=Path, action="append", default=[], help="overlay MWo3; hanya untuk --elf, boleh diulang")
    parser.add_argument("--title", help="judul yang tampil di launcher")
    parser.add_argument("--prepare-private", action="store_true", help="isi private/ lalu berhenti, tanpa rekompilasi")
    parser.add_argument("--out", type=Path, default=ROOT / "Engine" / "generated")
    args = parser.parse_args()

    if args.iso:
        name, elf = boot_program(args.iso)
        overlays = disc_overlays(args.iso)
    else:
        name, elf = args.elf.name, args.elf.read_bytes()
        overlays = {path.name: path.read_bytes() for path in args.overlay}
        if not all(has_code(data) for data in overlays.values()):
            raise Failure("Overlay tidak memuat kode.")
    if elf[:4] != b"\x7fELF" or struct.unpack_from("<H", elf, 18)[0] != 8:
        raise Failure("Program boot bukan ELF MIPS PS2.")
    serial = name.upper().replace("_", "-").replace(".", "")
    digest = hashlib.sha256(elf).hexdigest()
    print(f"Program boot {name} ({len(elf):,} byte), sha256 {digest}")

    for overlay, data in overlays.items():
        print(f"Overlay {overlay} ({len(data):,} byte)")

    if args.prepare_private:
        private = ROOT / "private"
        shutil.rmtree(private / "overlays", ignore_errors=True)
        (private / "overlays").mkdir(parents=True)
        for overlay, data in overlays.items():
            (private / "overlays" / overlay).write_bytes(data)
        (private / "boot.elf").write_bytes(elf)
        (private / "name.txt").write_text(name + "\n", encoding="utf-8")
        if args.title:
            (private / "title.txt").write_text(args.title + "\n", encoding="utf-8")
        for source, target in ((args.toml, "game.toml"), (args.csv, "game.csv")):
            if source and source.resolve() != (private / target).resolve():
                shutil.copyfile(source, private / target)
        print(f"Siap di {private}. Simpan hanya di repo PRIVAT.")
        return

    tools = recompiler_tools()
    work = ROOT / "work" / serial
    work.mkdir(parents=True, exist_ok=True)
    image, entry = boot_segment(elf)
    ranges = codemap.program_ranges(image, entry) if image else []
    main_references = (codemap.pointers(image, ranges), codemap.calls(image, ranges)) if image else ((), ())
    parts = {}
    pointed, called = set(), set()
    for overlay, data in sorted(overlays.items()):
        part = codemap.Image(struct.unpack_from("<I", data, 8)[0], data)
        parts[overlay] = part, codemap.overlay_ranges(part)
        pointed |= codemap.pointers(*parts[overlay])
        called |= codemap.calls(*parts[overlay])
    output = recompile(tools, work, name, elf, image, ranges, entry, (pointed, called), args.toml, args.csv)
    sources = [p for p in output.glob("*.cpp") if p.name != "register_functions.cpp"]
    if not sources:
        raise Failure("Recompiler tidak menghasilkan kode.")
    overlay_functions = 0
    tags = []
    for overlay, (part, ranges) in parts.items():
        tag = "ovl_" + re.sub(r"\W", "_", Path(overlay).stem.lower())
        result = recompile(tools, work / tag, overlay, None, part, ranges, ranges[0][0], main_references)
        overlay_functions += adopt_overlay(result, output, tag, part)
        tags.append(tag)
    write_main_table(output, tags)
    functions = len(sources) + overlay_functions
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
