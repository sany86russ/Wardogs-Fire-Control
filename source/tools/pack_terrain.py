"""Build a local WDT from a supported, independently obtained elevation grid.

Offline tool only. No map data is included in the repository.
The WebP is a lossless array of encoded heights, not a rendered map.
"""
import argparse
import hashlib
import io
import json
from pathlib import Path
import struct
from zipfile import ZipFile
import zlib

import numpy as np
from PIL import Image
import zstandard


SOURCES = {
    "sabatulo": "74206b5a905e4ea6500f1fb4973dff0ed75ec2087e1fb9800ae0249d3060202b",
    "bakurani": "a7390ec4edb492a6c3285f2886472443b2b794035bf4521c1da8c3d5d5f01e33",
}
QUADS = 256
# DA_UI_Russia bounds are -8160..8160 m on both axes. The 16384-pixel
# texture is a different quantity. Samples are at the centres of cells.
SPAN = 163.2


def decode_sabatulo(source: Path) -> np.ndarray:
    with source.open("rb") as stream:
        raw = stream.read(1_562_430 + 1)
    if hashlib.sha256(raw).hexdigest() != SOURCES["sabatulo"]:
        raise ValueError("Unsupported Sabatulo raster or SHA-256 mismatch")
    with Image.open(io.BytesIO(raw), formats=["WEBP"]) as image:
        if image.size != (2048, 2048) or image.mode != "RGB" or raw[12:16] != b"VP8L":
            raise ValueError("Expected a lossless 2048 x 2048 RGB grid")
        channels = np.asarray(image)
    codes = (channels[:, :, 0].astype(np.uint16) << 8) | channels[:, :, 1]
    if np.any(channels[:, :, 2]) or codes.min() == 0:
        raise ValueError("Invalid or missing ground samples")
    # Code 1 represents 81 m. WDT's base is zero so that the original
    # quarter-metre increments are retained exactly.
    if codes.max() > 1 + (819 - 81) * 4:
        raise ValueError("Sample outside the declared Sabatulo range")
    return codes + 81 * 4 - 1


def decode_bakurani(source: Path) -> np.ndarray:
    member = "wardogs-data-26615518/assets/maps/kavkazi/heightmap.png"
    with ZipFile(source) as archive:
        if archive.getinfo(member).file_size != 133_523_844:
            raise ValueError("Unexpected Bakurani grid size")
        raw = archive.read(member)
    if hashlib.sha256(raw).hexdigest() != SOURCES["bakurani"]:
        raise ValueError("Bakurani grid SHA-256 mismatch")
    with Image.open(io.BytesIO(raw), formats=["PNG"]) as image:
        if image.size != (8192, 8192) or image.mode != "I;16":
            raise ValueError("Expected an unsigned 16-bit 8192 x 8192 grid")
        # Build 26615518 Kavkazi terrain.json specifies -1008.27..106.47 m.
        # Round once to decimetres and bias into the unsigned WDT range.
        metres = -1008.27 + np.arange(65536) * (106.47 + 1008.27) / 65535
        lookup = (np.rint(metres * 10) + 10083).astype(np.uint16)
        return lookup[np.asarray(image)]


def encode(grid: np.ndarray, map_id: str) -> bytes:
    # The half cell at each outer edge repeats its nearest sample. Store
    # shared vertices on both sides of each seam for the WDT interpolator.
    side = grid.shape[0]
    indices = range(-1, side // QUADS)
    base, step = (0, 0.25) if map_id == "sabatulo" else (-10083, 0.1)
    metadata = {
        "format": "wardogs-terrain-pack-v1", "mapId": map_id,
        "sourceSha256": SOURCES[map_id], "chunkCount": len(indices) ** 2,
        "chunkXMin": indices[0], "chunkYMin": indices[0],
        "chunkXMax": indices[-1], "chunkYMax": indices[-1],
        "chunkQuads": QUADS, "verticesPerSide": QUADS + 1,
        "gameUnitsToLandscapeQuadsX": side / SPAN,
        "gameUnitsToLandscapeQuadsY": -side / SPAN,
        "globalQuadOffsetX": -0.5, "globalQuadOffsetY": side - 0.5,
        "heightBaseDecimeters": base, "heightStepMeters": step,
        "coverage": {"gameXMin": 0, "gameXMax": SPAN, "gameYMin": 0, "gameYMax": SPAN},
    }
    header = json.dumps(metadata, sort_keys=True, separators=(",", ":")).encode("ascii")
    pack = io.BytesIO()
    pack.write(struct.pack("<8sII", b"WDTRN2M1", len(header), metadata["chunkCount"]))
    pack.write(header)
    compressor = zstandard.ZstdCompressor(level=10)
    padded = np.pad(grid, ((QUADS, 1), (QUADS, 1)), mode="edge")
    for y in indices:
        for x in indices:
            i, j = (x + 1) * QUADS, (y + 1) * QUADS
            block = padded[j:j + QUADS + 1, i:i + QUADS + 1].astype("<u2")
            raw = block.tobytes()
            # Reverse the reader's two cumulative sums modulo 2^16.
            block[:, 1:] -= block[:, :-1]
            block[1:, :] -= block[:-1, :]
            payload = compressor.compress(block.tobytes())
            pack.write(struct.pack("<hhIII", x, y, len(payload), len(raw), zlib.crc32(raw)))
            pack.write(payload)
    return pack.getvalue()


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--map", choices=SOURCES, required=True)
    parser.add_argument("source", type=Path)
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    decode = decode_sabatulo if args.map == "sabatulo" else decode_bakurani
    pack = encode(decode(args.source), args.map)
    digest = hashlib.sha256(pack).hexdigest()
    args.directory.mkdir(parents=True, exist_ok=True)
    target = args.directory / f"{args.map}.wdt"
    if target.exists():
        if target.read_bytes() != pack:
            raise FileExistsError(f"Refusing to overwrite {target}")
    else:
        with target.open("xb") as stream:
            stream.write(pack)
    print(f"{digest}  {target}")


if __name__ == "__main__":
    main()
