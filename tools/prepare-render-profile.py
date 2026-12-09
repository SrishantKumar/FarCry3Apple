"""Build derived Dunia archives for the Mac graphics preset from the retail archives."""

import argparse
import lzma
from pathlib import Path
import re
import shutil
import struct
from tempfile import TemporaryDirectory
from xml.etree import ElementTree


# Dunia CRC64 of engine\settings\defaultrenderconfig.xml.
RENDER_CONFIG = 0x9B0BAE4645EFEAF5
ENTRY = struct.Struct(">QIII")
ARCHIVES = ("startup", "common", "common_2")


def mac_profile(payload, unpacked_size):
    if len(payload) < 6 or payload[0] != 0:
        raise ValueError("Unsupported Dunia compression header")
    properties = payload[1]
    filters = [dict(id=lzma.FILTER_LZMA1, lc=properties % 9, lp=properties // 9 % 5,
                    pb=properties // 45, dict_size=int.from_bytes(payload[2:6], "little"))]
    xml = lzma.LZMADecompressor(format=lzma.FORMAT_RAW, filters=filters).decompress(payload[6:])
    if len(xml) != unpacked_size:
        raise ValueError("Render configuration has an unexpected uncompressed size")
    root = ElementTree.fromstring(xml)
    single = root.find(".//RenderQuality/quality[@id='xenon']")
    light = root.find(".//RenderQuality/quality[@id='xenon_splitscreen']")
    if single is None or light is None:
        raise ValueError("Missing console graphics profiles")
    # Retain the original encoding and all other settings, including the multiplayer profiles.
    tag = rb'<quality\s+id="%s"(?=\s+ResolutionX=)[^>]*?/>'
    lighter_tag = re.search(tag % b"xenon_splitscreen", xml)
    if lighter_tag is None:
        raise ValueError("Unsupported console profile layout")
    replacement = lighter_tag[0].replace(b'id="xenon_splitscreen"', b'id="xenon"', 1)
    updated, matches = re.subn(tag % b"xenon", lambda _: replacement, xml)
    if matches != 1:
        raise ValueError("Expected one single-player console graphics profile")
    return payload[:6] + lzma.compress(updated, format=lzma.FORMAT_RAW, filters=filters), len(updated)


def write_pair(source, dest, name):
    index = bytearray((source / f"{name}.fat").read_bytes())
    count = struct.unpack_from("<I", index, 20)[0]
    if 24 + count * ENTRY.size > len(index):
        raise ValueError(f"Truncated {name}.fat")
    for i in range(count):
        pos = 24 + ENTRY.size * i
        key, size, high, low = ENTRY.unpack_from(index, pos)
        if key == RENDER_CONFIG:
            break
    else:
        raise ValueError(f"No DefaultRenderConfig.xml in {name}.fat")
    archive = source / f"{name}.dat"
    with archive.open("rb") as stream:
        stream.seek(high * 4 + (low >> 30))
        payload = stream.read(low & 0x3FFFFFFF)
    if len(payload) != low & 0x3FFFFFFF or size & 3:
        raise ValueError(f"Unexpected entry layout in {name}.fat")
    packed, unpacked_size = mac_profile(payload, size >> 2)
    target = dest / archive.name
    shutil.copyfile(archive, target)
    with target.open("ab") as stream:
        offset = stream.tell()
        stream.write(packed)
    ENTRY.pack_into(index, pos, key, unpacked_size << 2, offset >> 2,
                    ((offset & 3) << 30) | len(packed))
    (dest / f"{name}.fat").write_bytes(index)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    if args.source.resolve() == args.output.resolve():
        parser.error("Output must be a separate build directory")
    args.output.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=args.output) as temporary:
        staging = Path(temporary)
        for name in ARCHIVES:
            write_pair(args.source, staging, name)
        for item in staging.iterdir():
            item.replace(args.output / item.name)


if __name__ == "__main__":
    main()
