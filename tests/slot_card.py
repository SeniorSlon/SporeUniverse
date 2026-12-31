"""Read the home planet from a Spore save before the test DLL is built."""

import struct

SAVE_HEADER = 0x01897c18
GAME_MODE = 0x04162d8c
SPACE = 0x01654c05  # Spore/CommonIDs.h, kGameSpace


def _unpack(data, size):
    # Same RefPack commands and output bounds as src/native_save_card.h.
    if data[:2] != b"\x10\xfb" or len(data) < 5 or int.from_bytes(data[2:5], "big") != size:
        raise ValueError("Invalid RefPack header")
    out = bytearray()
    pos = 5
    while pos < len(data):
        control = data[pos]
        pos += 1
        literals, length, distance = control & 3, 0, 0
        if control < 0x80:
            length = ((control & 28) >> 2) + 3
            distance = ((control & 96) << 3) + data[pos] + 1
            pos += 1
        elif control < 0xc0:
            literals = data[pos] >> 6
            length = (control & 63) + 4
            distance = ((data[pos] & 63) << 8) + data[pos + 1] + 1
            pos += 2
        elif control < 0xe0:
            length = ((control & 12) << 6) + data[pos + 2] + 5
            distance = ((control & 16) << 12) + (data[pos] << 8) + data[pos + 1] + 1
            pos += 3
        elif control < 0xfc:
            literals = ((control & 31) << 2) + 4
        if pos + literals > len(data) or len(out) + literals + length > size:
            raise ValueError("Invalid RefPack length")
        out.extend(data[pos:pos + literals])
        pos += literals
        if distance > len(out):
            raise ValueError("Invalid RefPack distance")
        for _ in range(length):
            out.append(out[-distance])
        if control >= 0xfc:
            break
    if len(out) != size:
        raise ValueError("Incomplete planet snapshot")
    return out


def _require_space(data):
    # The first serialized object is cSavedGameHeader. Its object count map
    # varies by slot, so walk the attribute lengths to find mGameMode.
    magic, size, count = struct.unpack_from(">III", data)
    start, end = 12 + count * 8, 8 + size
    if magic != 0x01a80d26 or not start <= end <= len(data):
        raise ValueError("Invalid saved game header")
    mode = None
    for key, length in struct.iter_unpack(">II", data[12:start]):
        if start + length > end:
            raise ValueError("Incomplete saved game header")
        if key == GAME_MODE:
            if length != 4 or mode is not None:
                raise ValueError("Invalid game mode field")
            mode = struct.unpack_from(">I", data, start)[0]
        start += length
    if start != end or mode is None:
        raise ValueError("Incomplete saved game header or missing game mode")
    if mode != SPACE:
        raise ValueError("Slot is not at the Space stage")


def _read_home(stream):
    # Mirror native_save_card::planetKey for DBPF 3 with shared index fields.
    header = struct.unpack("<24I", stream.read(96))
    if header[:2] != (0x46504244, 3) or not 4 <= header[11] <= 1024 * 1024:
        raise ValueError("Invalid DBPF header")
    stream.seek(header[16])
    index = stream.read(header[11])
    if len(index) != header[11]:
        raise ValueError("Incomplete DBPF index")
    words = iter(struct.iter_unpack("<I", index))

    def word():
        return next(words)[0]

    flags = word()
    if flags & ~7:
        raise ValueError("Unsupported DBPF index")
    # Fields shared by all entries appear once after the flags. Check the
    # entire table fits before returning a snapshot found in an early entry.
    shared = [word() if flags & (1 << i) else None for i in range(3)]
    common = sum(field is not None for field in shared)
    if 4 + common * 4 + header[9] * (8 - common) * 4 > len(index):
        raise ValueError("Incomplete DBPF index")
    space = False
    home = None
    for _ in range(header[9]):
        key = [word() if field is None else field for field in shared]
        instance, offset, stored, size, compression = [word() for _ in range(5)]
        is_header = key == [SAVE_HEADER, SAVE_HEADER, 0] and instance == SAVE_HEADER
        if not is_header and (key != [0x03275728, 0, 0] or instance != 0x0179d304):
            continue
        stored &= 0x7fffffff
        if not 0 < stored <= 1024 * 1024 or not 0 < size <= 1024 * 1024:
            raise ValueError("Invalid slot record size")
        stream.seek(offset)
        data = stream.read(stored)
        if len(data) != stored:
            raise ValueError("Incomplete slot record")
        if compression & 0xffff:
            data = _unpack(data, size)
        if len(data) != size:
            raise ValueError("Incorrect slot record length")
        if is_header:
            if space:
                raise ValueError("Duplicate saved game header")
            _require_space(data)
            space = True
            continue
        if home is not None:
            raise ValueError("Duplicate planet snapshot")
        descriptor = bytes.fromhex("057a58cf00000025")
        start = data.find(descriptor)
        if start < 0 or start + len(descriptor) + 37 > size:
            raise ValueError("Missing home planet field")
        home = struct.unpack_from(">I", data, start + len(descriptor) + 4)[0]
    if not space:
        raise ValueError("Missing saved game header")
    if home is None:
        raise ValueError("Missing planet snapshot")
    return home


def slot_home(path):
    try:
        with path.open("rb") as stream:
            return _read_home(stream)
    except (ValueError, StopIteration, IndexError, struct.error) as error:
        reason = str(error) if isinstance(error, ValueError) else "Truncated slot"
        raise ValueError(f"Cannot read home planet from {path}. {reason}. Choose a complete Space slot.") from error
