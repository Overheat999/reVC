# -*- coding: utf-8 -*-
"""把 res/radaricons 里的 PNG 打包成 gamefiles/models/radaricons.txd（本分支加的小地图图标）。

用法:  python build_radar_icons.py [工程根目录] [--check]
       工程根目录默认是当前目录。--check 只核对 txd 和图片是否一致，不写文件。

每个 PNG 是一张贴图，贴图名就是文件名（不含扩展名），对应 src/core/RadarIcons.cpp 表里的第二列。
图片要求：正方形，边长是 2 的幂，16 到 256。打包成 32 位、带全套缩小级别的贴图，过滤方式和
hud.txd 里原有的图标相同。打包后把 gamefiles/models/radaricons.txd 拷到游戏的 models 目录。

表里用到的贴图没有图片、图片不合要求、或者（--check）txd 和图片对不上时，退出码为 1。
需要 Pillow（pip install pillow）。
"""
import os
import re
import struct
import sys

try:
    from PIL import Image
except ImportError:
    Image = None

RW_VERSION = 0x1003FFFF          # 和 hud.txd 相同
FILTER = 0x1106                  # 三线性过滤，重复寻址：hud.txd 里图标用的值
FORMAT = 0x8500                  # 8888，带缩小级别
ROW = re.compile(r'\{\s*"([a-z0-9_]+)"\s*,\s*"([A-Za-z0-9_]+)"\s*,\s*"([a-z0-9_.]+)"\s*\}')


def chunk(kind, payload):
    return struct.pack("<III", kind, len(payload), RW_VERSION) + payload


def levels(image):
    """从原图一直缩到 1x1。先乘上透明度再缩，边缘才不会发黑。"""
    out = [image]
    size = image.size[0]
    soft = image.convert("RGBa")
    while size > 1:
        size //= 2
        out.append(soft.resize((size, size), Image.LANCZOS).convert("RGBA"))
    return out


def texture(name, image):
    mips = levels(image)
    data = b""
    for mip in mips:
        raw = mip.tobytes("raw", "BGRA")
        data += struct.pack("<I", len(raw)) + raw
    head = struct.pack("<II32s32sIIHHBBBB", 8, FILTER, name.encode("ascii").ljust(32, b"\0"), b"\0" * 32,
                       FORMAT, 1, image.size[0], image.size[1], 32, len(mips), 4, 0)
    return chunk(0x15, chunk(0x01, head + data) + chunk(0x03, b""))


def pack(pictures):
    body = chunk(0x01, struct.pack("<HH", len(pictures), 0))
    body += b"".join(texture(name, image) for name, image in pictures)
    return chunk(0x16, body + chunk(0x03, b""))


def unpack(data):
    """txd 里每张贴图的 (名字, 边长, 级别数, 最大一级的像素)；读不懂时返回 None。"""
    try:
        kind, size, _ = struct.unpack_from("<III", data, 0)
        if kind != 0x16:
            return None
        pos, end, out = 12, 12 + size, []
        _, s, _ = struct.unpack_from("<III", data, pos)
        pos += 12 + s
        while pos < end:
            kind, s, _ = struct.unpack_from("<III", data, pos)
            if kind == 0x15:
                head = pos + 24
                name = data[head + 8:head + 40].split(b"\0")[0].decode("ascii")
                fmt, _, w, h, depth, count, _, comp = struct.unpack_from("<IIHHBBBB", data, head + 72)
                first = struct.unpack_from("<I", data, head + 88)[0]
                if fmt != FORMAT or depth != 32 or comp != 0 or w != h or first != w * h * 4:
                    return None
                out.append((name, w, count, data[head + 92:head + 92 + first]))
            pos += 12 + s
        return out
    except (struct.error, UnicodeDecodeError):
        return None


def main(argv):
    if Image is None:
        raise SystemExit("需要 Pillow：pip install pillow")
    root, check = ".", False
    for a in argv:
        if a in ("-h", "--help"):
            print(__doc__)
            return 0
        if a == "--check":
            check = True
        elif a.startswith("-"):
            raise SystemExit("不认识的参数 %s（-h 看用法）" % a)
        else:
            root = a
    source = os.path.join(root, "res", "radaricons")
    table = os.path.join(root, "src", "core", "RadarIcons.cpp")
    target = os.path.join(root, "gamefiles", "models", "radaricons.txd")
    for path in (source, table):
        if not os.path.exists(path):
            raise SystemExit("找不到 %s：参数应为工程根目录（里面有 src 文件夹的那一层）" % path)

    problems = []
    pictures = []
    for name in sorted(os.listdir(source)):
        if not name.lower().endswith(".png"):
            continue
        stem = name[:-4]
        image = Image.open(os.path.join(source, name)).convert("RGBA")
        w, h = image.size
        if not re.match(r"^[A-Za-z0-9_]{1,31}$", stem):
            problems.append("%s: 文件名只能用字母、数字和下划线，最多 31 个字符" % name)
        elif w != h or w < 16 or w > 256 or w & (w - 1):
            problems.append("%s: 是 %dx%d，要求正方形、边长为 16 到 256 之间的 2 的幂" % (name, w, h))
        else:
            pictures.append((stem, image))
    have = {stem for stem, _ in pictures}
    with open(table, encoding="utf-8") as f:
        rows = ROW.findall(f.read())
    if not rows:
        problems.append("%s 里没有读到图标表" % table)
    for icon, tex, _ in rows:
        if tex not in have:
            problems.append("图标 %s 用的贴图 %s 在 %s 里没有图片" % (icon, tex, source))
    used = {tex for _, tex, _ in rows}
    for stem in sorted(have - used):
        print("提示: %s.png 没有被图标表用到，仍会打进 txd" % stem)

    if not problems:
        if check:
            packed = None
            if os.path.isfile(target):
                with open(target, "rb") as f:
                    packed = unpack(f.read())
            if packed is None:
                problems.append("%s 不存在或不是本脚本打出的格式，请重新打包" % target)
            else:
                want = [(stem, image.size[0], len(levels(image)), image.tobytes("raw", "BGRA")) for stem, image in pictures]
                if packed != want:
                    problems.append("%s 和 %s 里的图片对不上，请重新打包" % (target, source))
        else:
            os.makedirs(os.path.dirname(target), exist_ok=True)
            with open(target, "wb") as f:
                f.write(pack(pictures))
            print("写出 %s，%d 字节" % (os.path.normpath(target), os.path.getsize(target)))

    print("共 %d 张贴图: %s" % (len(pictures), "、".join("%s(%d)" % (stem, image.size[0]) for stem, image in pictures)))
    for p in problems:
        print("问题: " + p)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
