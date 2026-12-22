"""Read stock FC4 assets for importers that need the original payload."""

import struct


def path_hash(path):
    value = 0
    for byte in path.lower().replace("/", "\\").encode():
        value ^= byte
        for _ in range(8):
            value = (value >> 1) ^ (0xd800000000000000 if value & 1 else 0)
    return value


def unpack(data, size):
    # Same LZO1X token format as src/dunia_lzo.hpp. No installer DLL required.
    cursor = 0
    out = bytearray()

    def pop():
        nonlocal cursor
        if cursor >= len(data):
            raise ValueError("truncated LZO stream")
        cursor += 1
        return data[cursor - 1]

    def length(n, mask):
        if n:
            return n
        while not (byte := pop()):
            mask += 255
        return mask + byte

    def copy(count):
        nonlocal cursor
        if cursor + count > len(data) or len(out) + count > size:
            raise ValueError("invalid literal count")
        out.extend(data[cursor:cursor + count])
        cursor += count

    previous = pop() - 17 if data and data[0] > 17 else 0
    copy(previous)
    while True:
        token = pop()
        tail = token & 3
        if token < 16 and not previous:
            previous = length(token, 15) + 3
            copy(previous)
            continue
        if token < 16:
            count = 2 if previous < 4 else 3
            distance = (1 if previous < 4 else 2049) + (token >> 2) + 4 * pop()
        elif token >= 64:
            count = (token >> 5) + 1
            distance = 1 + ((token >> 2) & 7) + 8 * pop()
        else:
            mask = 31 if token >= 32 else 7
            count = length(token & mask, mask) + 2
            word = pop() | (pop() << 8)
            tail, distance = word & 3, word >> 2
            if token >= 32:
                distance += 1
            else:
                distance += (token & 8) << 11
                if not distance:
                    if token != 17 or tail or cursor != len(data) or len(out) != size:
                        raise ValueError("invalid LZO trailer")
                    return bytes(out)
                distance += 16384
        if distance > len(out) or len(out) + count > size:
            raise ValueError("invalid LZO match")
        start = len(out) - distance
        chunk = out[start:start + count]
        out.extend((chunk * ((count + distance - 1) // distance))[:count])
        copy(tail)
        previous = tail


def reader(data_dir):
    tables = {}

    def read_asset(path):
        key = path_hash(path)
        for stem in ("patch_hd", "patch", "common"):
            fat = data_dir / (stem + ".fat")
            if not fat.exists():
                continue
            if stem not in tables:
                raw = fat.read_bytes()
                magic, version, _, _, _, count = struct.unpack_from("<6I", raw)
                if (magic, version) != (0x46415432, 9) or len(raw) < 24 + count * 20:
                    raise ValueError(f"bad index: {fat}")
                tables[stem] = {(hi << 32) | lo: (meta, off, packed)
                                for hi, lo, meta, off, packed in struct.iter_unpack(
                                    "<5I", memoryview(raw)[24:24 + count * 20])}
            if key not in tables[stem]:
                continue
            meta, off, packed = tables[stem][key]
            size = packed & 0x3fffffff
            with fat.with_suffix(".dat").open("rb") as stream:
                stream.seek((off << 2) | (packed >> 30))
                data = stream.read(size)
            if len(data) != size or (meta & 3) > 1:
                raise ValueError(f"invalid entry: {path}")
            return unpack(data, meta >> 2) if meta & 1 else data
        raise FileNotFoundError(f"{path} not found in {data_dir}. Specify --data-dir.")

    return read_asset
