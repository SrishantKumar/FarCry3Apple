"""Extract the retail Far Cry 3 XGD3 game partition."""
from pathlib import Path
import struct

def extract(image, destination, verify=False):
    base = 0x2080000
    sector = 2048
    with image.open("rb") as disc:
        def read(offset, size):
            disc.seek(base + offset)
            data = disc.read(size)
            if len(data) != size:
                raise ValueError("Incomplete disc image")
            return data

        header = read(32 * sector, 28)
        if header[:20] != b"MICROSOFT*XBOX*MEDIA":
            raise ValueError("Expected an XGD3 game partition")
        directories = set()
        def directory(block, size, folder):
            if block in directories:
                raise ValueError("Repeated directory")
            directories.add(block)
            if not verify:
                folder.mkdir(parents=True, exist_ok=True)
            buf = read(block * sector, size)
            pending = [0] if size else []
            visited = set()
            while pending:
                pos = pending.pop()
                if pos in visited:
                    raise ValueError("Invalid directory tree")
                visited.add(pos)
                left, right, start, length, flags, count = struct.unpack_from("<HHIIBB", buf, pos)
                name = buf[pos+14:pos+14+count].decode("ascii")
                if not name or name in (".", "..") or "/" in name or "\\" in name:
                    raise ValueError("Invalid disc path")
                path = folder / name
                if path.is_symlink():
                    raise ValueError("Unexpected symbolic link")
                if flags & 16:
                    directory(start, length, path)
                else:
                    print(path, flush=True)
                    with path.open("rb" if verify else "wb") as out:
                        if verify and path.stat().st_size != length:
                            raise ValueError(f"Incorrect size for {path}")
                        for offset in range(0, length, 4 << 20):
                            data = read(start * sector + offset, min(length-offset, 4 << 20))
                            if verify:
                                if out.read(len(data)) != data:
                                    raise ValueError(f"Content mismatch in {path} at {offset}")
                            else:
                                out.write(data)
                pending.extend(child*4 for child in (left, right) if child)
        directory(*struct.unpack_from("<II", header, 20), destination)

if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    parser.add_argument("destination", type=Path)
    parser.add_argument("--verify", action="store_true")
    args = parser.parse_args()
    extract(args.image, args.destination, args.verify)
