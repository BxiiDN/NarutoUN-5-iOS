"""Tells code from data in PS2 programs that carry no section table.

Retail programs are often one big read-write-execute segment. PS2Recomp then translates strings,
textures and VU microcode as if they were EE code, and rejects jump tables because they seem to
live in code. This module finds the ranges that hold instructions, and writes an ELF whose sections
say so.
"""
import struct

JR_RA = 0x03E00008
ERET = 0x42000018
SPECIAL = set(range(0, 48)) - {1, 5, 14, 21, 30, 31, 40, 41} | {48, 49, 50, 51, 52, 54, 56, 58, 59, 60, 62, 63}
SPECIAL |= {40, 41}                                # mfsa, mtsa
REGIMM = {0, 1, 2, 3, 8, 9, 10, 11, 12, 14, 16, 17, 18, 19, 24, 25}
MMI = {0, 1, 4, 8, 9, 16, 17, 18, 19, 24, 25, 26, 27, 32, 33, 40, 41, 48, 49, 52, 54, 55, 60, 62, 63}
OPCODES = set(range(0, 19)) | set(range(20, 32)) - {29} | set(range(32, 48)) | {49, 51, 54, 55, 57, 62, 63} | {28}


def valid(word):
    """Could this word be an R5900 instruction a compiler would emit?"""
    op = word >> 26
    if op not in OPCODES:
        return False
    if op == 0:
        return (word & 63) in SPECIAL
    if op == 1:
        return (word >> 16 & 31) in REGIMM
    if op == 28:
        return (word & 63) in MMI
    if op == 16:
        return (word >> 21 & 31) in (0, 4, 8, 16)
    if op == 17:
        return (word >> 21 & 31) in (0, 2, 4, 6, 8, 16, 20)
    if op == 18:
        return (word >> 21 & 31) in (1, 2, 5, 6, 8) or bool(word >> 25 & 1)
    return True


class Image:
    """One program or overlay as it sits in memory."""

    def __init__(self, base, data):
        self.base = base
        self.data = data[:len(data) & ~3]
        self.end = base + len(self.data)
        self.words = struct.unpack(f"<{len(self.data) // 4}I", self.data)

    def __contains__(self, address):
        return self.base <= address < self.end and not address & 3

    def __getitem__(self, address):
        return self.words[(address - self.base) >> 2]


def code_end(image, start):
    """End of the unbroken run of instructions at `start`: just past its last `jr ra`."""
    address = last = start
    while address in image and valid(image[address]):
        if image[address] == JR_RA:
            last = address + 8
        address += 4
    return min((last + 7) & ~7, image.end)


def constructors(image, after):
    """Static constructors live in the data segment, followed at once by the table that lists them."""
    address = after
    while address < image.end:
        first = address
        while address in image and image[address] in image and not image[address] & 7 and image[address] < first \
                and (address == first or image[address] > image[address - 4]):
            address += 4
        if address - first >= 12 and image[first] >= after and code_end(image, image[first]) + 32 > first \
                and all(plausible(image, image[a]) for a in range(first, address, 4)):
            return image[first], first
        address = max(address, first + 4)
    return None


def plausible(image, address, length=6):
    """The first instructions decode, and are not a run of zeroes."""
    if address not in image or not image[address]:
        return False
    for at in range(address, min(address + length * 4, image.end), 4):
        if not valid(image[at]):
            return False
        if image[at] == JR_RA:
            break
    return True


def after_function(image, address):
    """True when the words before `address` end another function, or are padding after one."""
    at = address - 4
    while at in image and image[at] == 0 and address - at < 64:
        at -= 4
    return any(a in image and (image[a] == JR_RA or image[a] >> 26 == 2 or image[a] == ERET) for a in (at, at - 4))


def program_ranges(image, entry):
    """Code ranges of a boot program without section headers."""
    ranges = [(entry & ~7, code_end(image, entry))]
    extra = constructors(image, ranges[0][1])
    return ranges + ([extra] if extra else [])


def overlay_ranges(image):
    """Code ranges of a Metrowerks overlay: 64 byte header, text, data, constructors, their table."""
    _, _, base, text, _, _, first, last = struct.unpack_from("<8I", image.data)
    ranges = [(base + 64, min(base + 64 + text, code_end(image, base + 64)))]
    listed = [image[a] for a in range(first, last, 4) if a in image and image[a] in image]
    outside = [a for a in listed if a >= ranges[0][1]]
    if outside:
        ranges.append((min(outside), (code_end(image, max(outside)) + 7) & ~7))
    return ranges


def pointers(image, ranges):
    """Every address that data or a lui/addiu pair could be taking, of code here or in another program."""
    found = set()
    code = 0
    high = {}
    for index, word in enumerate(image.words):
        address = image.base + index * 4
        while code < len(ranges) and address >= ranges[code][1]:
            code += 1
        if code == len(ranges) or address < ranges[code][0]:
            found.add(word)
        elif word >> 26 == 15:                                       # lui
            high[word >> 16 & 31] = (word & 0xFFFF) << 16
        elif word >> 26 == 9 and word >> 21 & 31 in high:            # addiu
            found.add(high[word >> 21 & 31] + (word & 0x7FFF) - (word & 0x8000) & 0xFFFFFFFF)
        elif word == JR_RA:
            high = {}
    return found


def function_pointers(image, ranges, pointed=(), called=()):
    """Functions that no call in `image` names: their address is taken, here or by the programs that share memory
    with it (`pointed`), or those programs call them (`called`)."""
    starts = {start for start, _ in ranges}                          # data precedes these, not a function
    starts.update(called)                                            # a jal is proof enough
    return sorted(address for address in pointers(image, ranges).union(pointed, called)
                  if not address & 7 and any(start <= address < end for start, end in ranges)
                  and plausible(image, address) and (address in starts or after_function(image, address)))


def calls(image, ranges):
    """Targets of every jal."""
    return {(image[a] & 0x3FFFFFF) << 2 for start, end in ranges for a in range(start, end, 4) if image[a] >> 26 == 3}


def write_elf(image, ranges, entry):
    """An ELF32 MIPS program holding the image, with .text and .data sections for `ranges`."""
    names, table = [b""], b"\0"
    sections = []                                                    # name, flags, start, end
    cursor = image.base
    for index, (start, end) in enumerate(ranges):
        if cursor < start:
            sections.append((f".data{index}", 3, cursor, start))
        sections.append((".text" if index == 0 else f".text{index}", 6, start, end))
        cursor = end
    if cursor < image.end:
        sections.append((".data", 3, cursor, image.end))

    offsets = {}
    for name in [s[0] for s in sections] + [".shstrtab"]:
        offsets[name] = len(table)
        table += name.encode() + b"\0"
    header, program = 52, 32
    body = 0x80
    strings = body + len(image.data)
    section_table = (strings + len(table) + 3) & ~3
    out = bytearray(section_table)
    out[body:body + len(image.data)] = image.data
    out[strings:strings + len(table)] = table
    out[0:16] = b"\x7fELF\x01\x01\x01" + bytes(9)
    struct.pack_into("<HHIIIIIHHHHHH", out, 16, 2, 8, 1, entry, header, section_table, 0x20924001,
                     header, program, 1, 40, len(sections) + 2, len(sections) + 1)
    struct.pack_into("<8I", out, header, 1, body, image.base, image.base, len(image.data), len(image.data), 7, 0x80)
    out += bytes(40)
    for name, flags, start, end in sections:
        out += struct.pack("<10I", offsets[name], 1, flags, start, body + start - image.base, end - start, 0, 0, 8, 0)
    out += struct.pack("<10I", offsets[".shstrtab"], 3, 0, 0, strings, len(table), 0, 0, 1, 0)
    return bytes(out)
