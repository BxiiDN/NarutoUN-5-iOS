#!/usr/bin/env python3
"""Builds the engine for this machine and runs every host test. Needs clang, lld, cmake, ninja.

No game is involved: the boot program is tests/fixture/fixture.s, assembled here and sent through
the same recompiler and runtime a real title uses.
"""
import concurrent.futures
import importlib.util
import os
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"
FIXTURE = BUILD / "fixture"
SECTOR = 2048


def run(*command, **kwargs):
    subprocess.run([str(c) for c in command], check=True, **kwargs)


def both(value, fmt):
    return struct.pack("<" + fmt, value) + struct.pack(">" + fmt, value)


def record(name, lba, size, directory):
    raw = name if isinstance(name, bytes) else name.encode()
    length = 33 + len(raw) + (len(raw) + 1) % 2
    body = bytes([length, 0]) + both(lba, "I") + both(size, "I") + bytes(7) + bytes([2 if directory else 0, 0, 0])
    return (body + both(1, "H") + bytes([len(raw)]) + raw).ljust(length, b"\0")


def make_iso(files, path):
    """Minimal ISO 9660 writer: {"DIR/NAME": bytes}, one folder level."""
    folders = sorted({n.split("/")[0] for n in files if "/" in n})
    lba = 18 + len(folders)
    places = {}
    for name, data in files.items():
        places[name] = lba
        lba += max(1, -(-len(data) // SECTOR))
    folder_lba = {name: 18 + i for i, name in enumerate(folders)}

    def directory(own, prefix):
        entries = record(b"\0", own, SECTOR, True) + record(b"\1", 17, SECTOR, True)
        if not prefix:
            entries += b"".join(record(f, folder_lba[f], SECTOR, True) for f in folders)
        for name, data in files.items():
            head, _, leaf = name.rpartition("/")
            if head == prefix:
                entries += record(leaf + ";1", places[name], len(data), False)
        assert len(entries) <= SECTOR
        return entries.ljust(SECTOR, b"\0")

    pvd = bytearray(SECTOR)
    pvd[0:7] = b"\x01CD001\x01"
    pvd[80:88] = both(lba, "I")
    pvd[156:190] = record(b"\0", 17, SECTOR, True)
    image = bytes(16 * SECTOR) + bytes(pvd) + directory(17, "")
    image += b"".join(directory(folder_lba[f], f) for f in folders)
    for data in files.values():
        image += data.ljust(max(1, -(-len(data) // SECTOR)) * SECTOR, b"\0")
    path.write_bytes(image)


def build():
    FIXTURE.mkdir(parents=True, exist_ok=True)
    elf = FIXTURE / "TEST_000.01"
    run("clang", "-target", "mips64el-none-elf", "-mabi=n32", "-march=mips3", "-mno-abicalls", "-fno-pic", "-c",
        ROOT / "tests/fixture/fixture.s", "-o", FIXTURE / "fixture.o")
    run("ld.lld", "-m", "elf32ltsmipn32", "-Ttext=0x100000", "-e", "_start", FIXTURE / "fixture.o", "-o", elf)
    run(sys.executable, ROOT / "tools/recomp.py", "--elf", elf, "--title", "Fixture", "--out", FIXTURE / "generated")
    run("cmake", "-S", ROOT / "Engine", "-B", BUILD / "host", "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
        "-DCMAKE_CXX_COMPILER=clang++", "-DCMAKE_C_COMPILER=clang", "-DPORT_BUILD_TESTS=ON",
        f"-DPORT_GENERATED={FIXTURE / 'generated'}")
    run("cmake", "--build", BUILD / "host", "--target", "port_tests")
    return elf


def prepare_discs(work, elf):
    files = {
        "SYSTEM.CNF": b"BOOT2 = cdrom0:\\TEST_000.01;1\r\nVER = 1.00\r\nVMODE = PAL\r\n",
        "TEST_000.01": elf.read_bytes(),
        "DATA/BIG.BIN": bytes(i * 7 & 255 for i in range(3 * 1024 * 1024 + 123)),
        "DATA/EMPTY.TXT": b"",
    }
    for name, data in files.items():
        target = work / "tree" / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
    make_iso(files, work / "disc.iso")
    (work / "truncated.iso").write_bytes((work / "disc.iso").read_bytes()[:200000])
    make_iso({**files, "..\\..\\EVIL": b"x"}, work / "evil.iso")
    make_iso({"README.TXT": b"x"}, work / "noboot.iso")
    (work / "garbage.iso").write_bytes(b"\xA5" * 100000)

    # The Python reader in tools/recomp.py must agree with the C++ one.
    spec = importlib.util.spec_from_file_location("recomp", ROOT / "tools/recomp.py")
    recomp = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(recomp)
    assert recomp.boot_program(work / "disc.iso") == ("TEST_000.01", files["TEST_000.01"])


def check_codemap():
    """Code ranges of programs without a section table, on synthetic images."""
    sys.path.insert(0, str(ROOT / "tools"))
    import codemap

    def words(*values):
        return struct.pack(f"<{len(values)}I", *values)

    function = (0x27BDFFF0, 0x24020001, 0x03E00008, 0x27BD0010)     # addiu sp; li v0,1; jr ra; addiu sp
    junk = (0xFFFFFFFF, 0x4F694376, 0x74202073, 0xFFFFFFFF)
    base, text = 0x100000, words(0, 0) + words(*function) * 4 + words(0, 0)
    data = base + len(text)
    first = data + 16 + 32
    constructors = first + 3 * 16
    program = text + words(*junk) + words(base + 8 + 16, base + 12, 0x1234, 0, 0, 0, 0, 0)
    program += words(*function) * 3 + words(first, first + 16, first + 32, 0) + words(*junk)
    image = codemap.Image(base, program)
    ranges = codemap.program_ranges(image, base + 8)
    assert ranges == [(base + 8, base + 72), (first, constructors)], [tuple(map(hex, r)) for r in ranges]
    assert codemap.function_pointers(image, ranges) == [base + 24, first, first + 16, first + 32]

    assert codemap.function_pointers(image, ranges, {base + 40, base + 44, base + 32}, {base + 48}) == [base + 24, base + 40, base + 48, first, first + 16, first + 32]

    body = words(*function) * 2
    header = words(0x336F574D, 7, 0x200000, len(body), 32, 0, 0x200000 + 64 + len(body) + 16, 0x200000 + 64 + len(body) + 20).ljust(64, b"\0")
    overlay = codemap.Image(0x200000, header + body + words(*function) + words(0x200000 + 64 + len(body), 0, 0, 0))
    assert codemap.overlay_ranges(overlay)[0] == (0x200040, 0x200040 + len(body))
    assert codemap.overlay_ranges(overlay)[1][0] == 0x200040 + len(body)
    caller = codemap.Image(0x200000, words(0x0C000000 | base + 40 >> 2, 0, 0x03E00008, 0, base + 24))
    assert codemap.calls(caller, [(0x200000, 0x200010)]) == {base + 40}
    assert codemap.pointers(caller, [(0x200000, 0x200010)]) == {base + 24}

    elf = codemap.write_elf(image, ranges, base + 8)
    count, names = struct.unpack_from("<HH", elf, 48)
    table = struct.unpack_from("<I", elf, 32)[0]
    code = [struct.unpack_from("<10I", elf, table + i * 40) for i in range(count)]
    assert [(s[3], s[3] + s[5]) for s in code if s[2] & 4] == ranges
    assert all(elf[s[4]:s[4] + s[5]] == program[s[3] - base:s[3] - base + s[5]] for s in code if s[3])
    print("codemap OK")


def main():
    check_codemap()
    elf = build()
    shutil.rmtree(BUILD / "test-work", ignore_errors=True)
    names = ["session", "audio", "overlay", "gif", "film", "disc", "card", "sha", "vu1", "unpack", "raster", "raster-threads"]
    threads = {"raster": "1", "raster-threads": "6"}    # one thread is the plain scalar path
    works = {name: BUILD / "test-work" / name for name in names}
    for work in works.values():
        work.mkdir(parents=True)
    prepare_discs(works["disc"], elf)

    def one(name):
        log = works[name] / "log.txt"
        with log.open("wb") as out:
            try:
                code = subprocess.run([BUILD / "host/port_tests", name, works[name], elf], stdout=out,
                                      stderr=subprocess.STDOUT, timeout=180,
                                      env={**os.environ, "PS2X_GS_THREADS": threads.get(name, "")}
                                      if name in threads else None).returncode
            except subprocess.TimeoutExpired:
                code = "timeout"
        return name, code, log.read_text(errors="replace")

    failed = False
    pictures = {}
    with concurrent.futures.ThreadPoolExecutor() as pool:
        for name, code, log in pool.map(one, names):
            print(f"{'PASS' if code == 0 else 'FAIL'} {name}")
            if code != 0:
                failed = True
                print(f"  exit {code}\n" + log[-3000:])
            if name in threads:
                pictures[name] = re.findall(r"^vram (\w+)", log, re.M)
    if not pictures["raster"] or pictures["raster"] != pictures["raster-threads"]:
        failed = True
        print(f"FAIL drawing with threads differs from drawing without: {pictures}")
    sys.exit(failed)


if __name__ == "__main__":
    main()
