# -*- coding: utf-8 -*-
"""Pack res/carshop/*.png into gamefiles/models/carshop.txd (dealership signage)."""
import os
import re
import struct
import sys

from PIL import Image

RW_VERSION = 0x1003FFFF
FILTER_CLAMP_TRILINEAR = 0x3306  # rwFILTERMIPLINEAR | (CLAMP<<8) | (CLAMP<<12)
FORMAT = 0x8500  # 8888 + mipmaps


def chunk(kind, payload):
    return struct.pack("<III", kind, len(payload), RW_VERSION) + payload


def levels(image):
    out = [image]
    w, h = image.size
    while w > 1 or h > 1:
        w = max(1, w // 2)
        h = max(1, h // 2)
        out.append(image.resize((w, h), Image.LANCZOS))
    return out


def texture(name, image):
    mips = levels(image)
    data = b""
    for mip in mips:
        raw = mip.tobytes("raw", "BGRA")
        data += struct.pack("<I", len(raw)) + raw
    w, h = image.size
    head = struct.pack(
        "<II32s32sIIHHBBBB",
        8,  # d3d8/librw platform id
        FILTER_CLAMP_TRILINEAR,
        name.encode("ascii").ljust(32, b"\0"),
        b"\0" * 32,
        FORMAT,
        0,  # hasAlpha = 0 (opaque painted enamel face)
        w,
        h,
        32,
        len(mips),
        4,  # raster type: texture
        0,  # compression: none
    )
    return chunk(0x15, chunk(0x01, head + data) + chunk(0x03, b""))


def pack(pictures):
    body = chunk(0x01, struct.pack("<HH", len(pictures), 0))
    body += b"".join(texture(name, image) for name, image in pictures)
    return chunk(0x16, body + chunk(0x03, b""))


def main(argv):
    root = argv[0] if argv else "."
    source = os.path.join(root, "res", "carshop")
    target = os.path.join(root, "gamefiles", "models", "carshop.txd")
    pictures = []
    for name in sorted(os.listdir(source)):
        if not name.lower().endswith(".png"):
            continue
        stem = name[:-4]
        if not re.match(r"^[A-Za-z0-9_]{1,31}$", stem):
            raise SystemExit("Invalid texture name: %s" % name)
        img = Image.open(os.path.join(source, name)).convert("RGBA")
        w, h = img.size
        if w < 16 or h < 16 or (w & (w - 1)) or (h & (h - 1)):
            raise SystemExit("Non-power-of-two texture %s: %dx%d" % (name, w, h))
        pictures.append((stem, img))
    if not pictures:
        raise SystemExit("No PNG textures found in %s" % source)
    os.makedirs(os.path.dirname(target), exist_ok=True)
    with open(target, "wb") as f:
        f.write(pack(pictures))
    print("Wrote %s (%d bytes): %s" % (
        os.path.normpath(target),
        os.path.getsize(target),
        ", ".join("%s(%dx%d)" % (n, im.size[0], im.size[1]) for n, im in pictures),
    ))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
