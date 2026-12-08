"""Prepare the English mix from the retail 6F6EAD36 opening movie."""
import pathlib
import struct
import subprocess
import sys
import tempfile

archive, destination, ffmpeg = sys.argv[1:]
with open(archive, "rb") as source:
    source.seek(1203675505)
    header = source.read(44)
    size, frames = struct.unpack_from("<II", header, 4)
    width, height, rate, divisor, _, tracks = struct.unpack_from("<6I", header, 20)
    if header[:3] != b"BIK" or (frames, width, height, rate, divisor, tracks) != (1557, 1280, 720, 30, 1, 8):
        raise ValueError("Opening movie differs from the supported retail disc")
    with tempfile.TemporaryDirectory() as folder:
        movie = pathlib.Path(folder) / "opening.bik"
        movie.write_bytes(header + source.read(size + 8 - len(header)))
        if movie.stat().st_size != size + 8:
            raise ValueError("Incomplete opening movie")
        output = pathlib.Path(destination)
        output.parent.mkdir(parents=True, exist_ok=True)
        temp = output.with_suffix(".tmp")
        subprocess.run([ffmpeg, "-v", "error", "-y", "-i", str(movie), "-filter_complex",
                        "[0:a:0]pan=stereo|c0=c0|c1=c0[v];[0:a:7][v]amix=inputs=2:normalize=0,alimiter=limit=0.98:level=0",
                        "-ar", "48000", "-f", "s16le", str(temp)], check=True)
        temp.replace(output)
