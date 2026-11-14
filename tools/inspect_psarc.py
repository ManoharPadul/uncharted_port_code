"""Inspect and optionally validate PSARC blocks without extracting or modifying them."""
import argparse
import fnmatch
import pathlib
import struct
import zlib


class Psarc:
    def __init__(self, path):
        self.path = pathlib.Path(path)
        self.file = self.path.open("rb")
        self.size = self.path.stat().st_size
        header = self.file.read(32)
        if len(header) != 32:
            raise ValueError("truncated header")
        magic, self.version, codec, toc, stride, count, self.block_size, flags = struct.unpack(
            ">4sI4sIIIII", header)
        if magic != b"PSAR" or codec != b"zlib":
            raise ValueError(f"unsupported archive magic/codec: {magic!r}/{codec!r}")
        if not (30 <= stride <= 1024 and 0 < count <= 1000000 and
                32 + count * stride <= toc <= min(self.size, 128 * 1024 * 1024) and
                1 <= self.block_size <= 16 * 1024 * 1024):
            raise ValueError("invalid table dimensions")
        table = self.file.read(toc - 32)
        if len(table) != toc - 32:
            raise ValueError("truncated table")
        self.entries = []
        for i in range(count):
            row = table[i * stride:(i + 1) * stride]
            self.entries.append((int.from_bytes(row[16:20], "big"),
                                 int.from_bytes(row[20:25], "big"),
                                 int.from_bytes(row[25:30], "big")))
        width = max(1, ((self.block_size - 1).bit_length() + 7) // 8)
        blocks = table[count * stride:]
        if len(blocks) % width:
            raise ValueError("incomplete block-size table")
        self.blocks = [int.from_bytes(blocks[i:i + width], "big")
                       for i in range(0, len(blocks), width)]
        if self.entries[0][1] > 64 * 1024 * 1024:
            raise ValueError("filename index exceeds inspection limit")
        names = b"".join(self.chunks(0)).decode("utf-8").splitlines()
        if len(names) != count - 1:
            raise ValueError(f"filename count {len(names)} does not match {count - 1} entries")
        self.names = ["<filename-index>"] + names

    def chunks(self, index):
        block, remaining, offset = self.entries[index]
        while remaining:
            if block >= len(self.blocks):
                raise ValueError(f"entry {index}: block table overrun")
            expected = min(remaining, self.block_size)
            packed = self.blocks[block] or self.block_size
            if offset + packed > self.size:
                raise ValueError(f"entry {index}: block extends beyond archive")
            self.file.seek(offset)
            data = self.file.read(packed)
            if len(data) != packed:
                raise ValueError(f"entry {index}: truncated block")
            if packed != expected:
                decoder = zlib.decompressobj()
                data = decoder.decompress(data, expected + 1)
                if not decoder.eof or decoder.unconsumed_tail or decoder.unused_data:
                    raise ValueError(f"entry {index}: malformed compressed block")
            if len(data) != expected:
                raise ValueError(f"entry {index}: block decoded to {len(data)}, expected {expected}")
            yield data
            remaining -= expected
            offset += packed
            block += 1

    def close(self):
        self.file.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archives", nargs="+")
    parser.add_argument("--match", action="append", default=[])
    parser.add_argument("--verify", action="store_true", help="decode and validate every block")
    args = parser.parse_args()
    failures = 0
    for path in args.archives:
        archive = None
        try:
            archive = Psarc(path)
            print(f"{path}: {len(archive.entries) - 1} entries, block={archive.block_size}, "
                  f"index OK")
            matches = 0
            for i, name in enumerate(archive.names[1:], 1):
                if any(fnmatch.fnmatchcase(name.lower(), p.lower()) for p in args.match):
                    print(f"  {name} ({archive.entries[i][1]} bytes)")
                    matches += 1
            if args.match:
                print(f"  {matches} matching entries")
            if args.verify:
                total = 0
                for i in range(len(archive.entries)):
                    for chunk in archive.chunks(i):
                        total += len(chunk)
                print(f"  all blocks OK; {total} decoded bytes")
        except (OSError, ValueError, zlib.error) as error:
            print(f"{path}: ERROR: {error}")
            failures += 1
        finally:
            if archive is not None:
                archive.close()
    return int(failures != 0)


if __name__ == "__main__":
    raise SystemExit(main())
