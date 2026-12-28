"""Reproduce Q3 or mixed-Q4 from StackChan's fixed W8 v5 layout."""
import argparse
import hashlib
import struct
import zlib
from pathlib import Path

import numpy as np


def quantize(orig, mixed4):
    assert orig[:8] == b'KLMW8v5\0'
    b = bytearray(orig)
    offset = 48
    segments = []

    def take(n):
        nonlocal offset
        p = (offset + 15) & ~15
        offset = p + n
        return p

    def floats(n):
        return take(n * 4)

    def mat(rows, cols, use_q4=True):
        p = take(rows * cols)
        s = floats(rows)
        w = np.frombuffer(orig, dtype=np.int8, count=rows * cols, offset=p).reshape(rows, cols).astype(np.float32)
        old = np.frombuffer(orig, dtype='<f4', count=rows, offset=s)
        bits = 4 if mixed4 and use_q4 else 3
        level = 2 ** (bits - 1) - 1
        step = np.maximum(np.max(np.abs(w), axis=1, keepdims=True) / level, 1e-6)
        for _ in range(8):
            q = np.clip(np.rint(w / step), -level, level)
            step = np.maximum((q * w).sum(1, keepdims=True) / np.maximum((q * q).sum(1, keepdims=True), 1e-6), 1e-6)
        q = np.clip(np.rint(w / step), -level, level).astype(np.int8)
        b[p:p + rows * cols] = q.tobytes()
        b[s:s + rows * 4] = (old * step[:, 0]).astype('<f4').tobytes()
        segments.append((p, rows * cols))

    take(1024 * 40)
    take(918 * 6)
    mat(1024, 256)
    floats(96 * 256)
    for block in range(4):
        # Embeddings, blocks 0-2, and adaptive routing/refinement use Q4.
        # Keep block 3 Q3 to fit the existing flash partition.
        q4 = block < 3
        floats(256)
        mat(768, 256, q4)
        mat(256, 256, q4)
        floats(256)
        mat(768, 256, q4)
        mat(256, 768, q4)
    floats(256)
    mat(3, 256)
    floats(3)
    floats(1)
    floats(2)
    mat(24, 256)
    floats(48)
    for rank in (16, 56, 16, 12):
        floats(256)
        floats(256)
        mat(rank, 256)
        mat(256, rank)
    assert offset == len(b), (offset, len(b))
    h = 2166136261
    for x in b[48:]:
        h = ((h ^ x) * 16777619) & 0xffffffff
    struct.pack_into('<I', b, 36, h)
    return b, segments


def pack_nibbles(raw, segments):
    # W8-compatible int8 matrix values become 4-bit exactly; float scales,
    # positional encodings, metadata and aligned gaps are preserved verbatim.
    packed = bytearray()
    cur = 0
    layout = []
    for off, n in segments:
        assert n % 2 == 0
        packed.extend(raw[cur:off])
        layout.append((off, n, len(packed)))
        x = np.frombuffer(raw, dtype=np.int8, count=n, offset=off).astype(np.int16) + 8
        assert x.min() >= 0 and x.max() <= 15
        packed.extend((x[::2] | (x[1::2] << 4)).astype(np.uint8).tobytes())
        cur = off + n
    packed.extend(raw[cur:])
    # Verify exactly the same reverse, in-place expansion as the firmware.
    restored = bytearray(len(raw))
    restored[:len(packed)] = packed
    end, pend = len(raw), len(packed)
    for off, n, poff in reversed(layout):
        assert end - off - n == pend - poff - n // 2
        restored[off + n:end] = restored[poff + n // 2:pend]
        for j in range(n - 1, -1, -1):
            v = (restored[poff + j // 2] >> (4 * (j % 2))) & 15
            restored[off + j] = (v - 8) & 255
        end, pend = off, poff
    assert end == pend and restored == raw
    return packed, layout


def main():
    p = argparse.ArgumentParser()
    p.add_argument('source', type=Path)
    p.add_argument('destination', type=Path)
    p.add_argument('--mixed4', action='store_true', help='Mixed Q3/Q4, losslessly nibble-packed before zlib')
    p.add_argument('--verify-header', type=Path)
    args = p.parse_args()
    orig = args.source.read_bytes()
    assert hashlib.sha256(orig).hexdigest() == '65afe1b36f683bc6d105b2fe5f9e77ba409225ebe3c611a5c0e6dd804fbb1310'
    raw, segments = quantize(orig, args.mixed4)
    if args.mixed4:
        packed, layout = pack_nibbles(raw, segments)
        zipped = zlib.compress(packed, 9)
        if args.verify_header:
            header = args.verify_header.read_text()
            assert f'#define LM_COMPRESSED_BYTES {len(zipped)}u' in header
            assert f'#define LM_RAW_BYTES {len(raw)}u' in header
            assert f'#define LM_PACKED_BYTES {len(packed)}u' in header
            assert f'#define LM_COMPRESSED_CRC 0x{zlib.crc32(zipped):08x}u' in header
            import re
            actual = [tuple(map(int, v)) for v in re.findall(r'\{(\d+)u,(\d+)u,(\d+)u\}', header)]
            assert actual == layout, 'Packed segments differ from firmware header'
    else:
        zipped = zlib.compress(raw, 9)
    args.destination.parent.mkdir(parents=True, exist_ok=True)
    args.destination.write_bytes(zipped)
    print('mixed4' if args.mixed4 else 'q3', len(raw), len(zipped), hashlib.sha256(zipped).hexdigest())


if __name__ == '__main__':
    main()
