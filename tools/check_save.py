# -*- coding: utf-8 -*-
"""检查 reVC（ACE1 v4）存档文件的结构。

用法:  python check_save.py <存档文件 reVCAcesfN.b> [更多文件...]

只读文件，不修改。检查内容:
  1. 块链能否走到零长度结束标记，校验和是否一致
  2. 首块的魔数 'ACE1' 与版本号 4
  3. 基础块数量是否为 23（首块 + 22 个）
  4. 每个扩展块的标签、版本、长度；已知标签的长度是否符合预期；有无重复标签
退出码 0 = 全部通过，1 = 有文件未通过。
"""
import struct
import sys

MAGIC = 0x31454341          # 'ACE1'
VERSION = 4
BASE_BLOCKS = 23            # 首块（简单变量 + 脚本）加 22 个基础块
CHUNK_HEADER = 8
MAX_BLOCK = 16 * 1024 * 1024
MAX_EXT = 64

BASE_NAMES = [
    "简单变量+脚本", "玩家角色", "车库", "游戏逻辑", "载具池", "物体池", "路径", "起重机",
    "拾取物", "电话亭", "重生点", "雷达标记", "区域", "帮派", "车辆生成器", "粒子",
    "音频脚本对象", "脚本路径", "玩家信息", "统计", "预设事件", "流式加载", "行人类型",
]

# 标签 -> (名称, {版本: 载荷字节数})
KNOWN = {
    "FGUN": ("机炮", {1: 13}),
    "HNGR": ("机库", {1: 8}),
    "AVIG": ("空中义警", {1: 12}),
    "PHON": ("大哥大", {1: 4}),
    "PROP": ("房产", {}),
    "SELL": ("军火贩子", {1: 4}),
    "OCAR": ("名下车辆", {}),
}
OCAR_HEAD_BYTES = 5         # 头字节数、辆数、每辆字节数、耐久档、改装位
OCAR_CAR_BYTES = 28         # 车型名 24 + 颜色 1 + 标志 1 + 备用 2
OCAR_MAX_CARS = 32
OCAR_DURABILITY = {0: "100%", 1: "150%", 2: "300%"}


def align4(n):
    return (n + 3) & ~3


def check(path):
    problems = []
    with open(path, "rb") as f:
        data = f.read()
    pos = 0
    checksum = 0
    blocks = []
    terminated = False
    while pos + 4 <= len(data) and len(blocks) < BASE_BLOCKS + MAX_EXT + 1:
        size_bytes = data[pos:pos + 4]
        size = struct.unpack_from("<I", data, pos)[0]
        pos += 4
        checksum += sum(size_bytes)
        if size == 0:
            terminated = True
            break
        aligned = align4(size)
        if aligned > MAX_BLOCK or pos + aligned > len(data):
            problems.append("第 %d 块长度 %d 超出文件范围" % (len(blocks), size))
            break
        body = data[pos:pos + aligned]
        checksum += sum(body)
        blocks.append((size, body))
        pos += aligned

    print("文件: %s  (%d 字节)" % (path, len(data)))
    if not terminated:
        problems.append("没有找到零长度结束标记")
    else:
        if pos + 4 > len(data):
            problems.append("结束标记之后缺少校验和")
        else:
            stored = struct.unpack_from("<I", data, pos)[0]
            if stored != (checksum & 0xFFFFFFFF):
                problems.append("校验和不一致: 文件 %08X, 计算 %08X" % (stored, checksum & 0xFFFFFFFF))
            if pos + 4 != len(data):
                problems.append("校验和之后还有 %d 字节多余数据" % (len(data) - pos - 4))

    if not blocks:
        problems.append("文件里没有任何块")
    else:
        head = blocks[0][1]
        if len(head) < 0x58:
            problems.append("首块太短")
        else:
            magic = struct.unpack_from("<I", head, 0x40)[0]
            ver_meta = struct.unpack_from("<I", head, 0x54)[0]
            version = ver_meta & 0xFFFF
            quick = (ver_meta >> 24) & 0xFF
            print("  魔数 %08X  版本 %d  快速存档标志 %d" % (magic, version, quick))
            if magic != MAGIC:
                problems.append("魔数不是 'ACE1'（可能是原版或更早的存档）")
            if version != VERSION:
                problems.append("版本是 %d，本版本只接受 %d" % (version, VERSION))

    if len(blocks) < BASE_BLOCKS:
        problems.append("基础块只有 %d 个，应为 %d 个" % (len(blocks), BASE_BLOCKS))
    else:
        print("  基础块:")
        for i in range(BASE_BLOCKS):
            size, body = blocks[i]
            inner = ""
            if i > 0 and len(body) >= 4:
                inner_size = struct.unpack_from("<I", body, 0)[0]
                inner = "  内层长度 %d" % inner_size
                if inner_size > size - 4:
                    problems.append("基础块 %d（%s）内层长度 %d 超过外层 %d" % (i, BASE_NAMES[i], inner_size, size))
            print("    %2d %-12s 外层长度 %7d%s" % (i, BASE_NAMES[i], size, inner))

        ext = blocks[BASE_BLOCKS:]
        print("  扩展块: %d 个" % len(ext))
        if len(ext) > MAX_EXT:
            problems.append("扩展块 %d 个，超过上限 %d" % (len(ext), MAX_EXT))
        seen = set()
        for i, (size, body) in enumerate(ext):
            if size < 4 + CHUNK_HEADER:
                problems.append("扩展块 %d 长度 %d，放不下块头" % (i, size))
                continue
            inner_size = struct.unpack_from("<I", body, 0)[0]
            if inner_size > size - 4 or inner_size < CHUNK_HEADER:
                problems.append("扩展块 %d 内层长度 %d 不合法（外层 %d）" % (i, inner_size, size))
                continue
            tag_raw, version, reserved = struct.unpack_from("<4sHH", body, 4)
            tag = tag_raw.decode("latin-1")
            payload = inner_size - CHUNK_HEADER
            name, sizes = KNOWN.get(tag, ("未知", {}))
            note = ""
            if tag in seen:
                problems.append("扩展块标签 %s 重复" % tag)
            seen.add(tag)
            if version == 0:
                problems.append("扩展块 %s 版本为 0" % tag)
            if reserved != 0:
                problems.append("扩展块 %s 保留字段不为 0" % tag)
            if version in sizes and payload != sizes[version]:
                problems.append("扩展块 %s v%d 载荷 %d 字节，应为 %d" % (tag, version, payload, sizes[version]))
            if tag == "PROP" and version == 1:
                entries = struct.unpack_from("<H", body, 4 + CHUNK_HEADER)[0] if payload >= 2 else -1
                if entries < 0 or payload != 2 + 9 * entries:
                    problems.append("扩展块 PROP v1 载荷 %d 字节，与条目数 %d 不符（应为 2 + 9 × 条目数）" % (payload, entries))
                elif entries > 64:
                    problems.append("扩展块 PROP v1 有 %d 条记录，超过上限 64" % entries)
                else:
                    note = "  （%d 条房产记录）" % entries
            if tag == "OCAR":
                at = 4 + CHUNK_HEADER
                head, cars, car_bytes = struct.unpack_from("<BBB", body, at) if payload >= 3 else (0, 0, 0)
                if payload < OCAR_HEAD_BYTES or head < OCAR_HEAD_BYTES:
                    problems.append("扩展块 OCAR 载荷 %d 字节、头 %d 字节，头至少 %d 字节" % (payload, head, OCAR_HEAD_BYTES))
                elif cars > 0 and car_bytes < OCAR_CAR_BYTES:
                    problems.append("扩展块 OCAR 每辆 %d 字节，少于 %d" % (car_bytes, OCAR_CAR_BYTES))
                elif payload < head + cars * car_bytes:
                    problems.append("扩展块 OCAR 载荷 %d 字节，放不下 %d 字节的头和 %d 辆（每辆 %d 字节）" % (payload, head, cars, car_bytes))
                else:
                    durability, fittings = struct.unpack_from("<BB", body, at + 3)
                    names = []
                    kept = set()
                    for k in range(cars):
                        car = body[at + head + k * car_bytes:][:car_bytes]
                        raw_name = car[:24].split(b"\0")[0]
                        model = "".join(chr(c) if 32 <= c < 127 else "\\x%02x" % c for c in raw_name) or "?"
                        # 游戏读档时的取舍：名字只能是 1 到 23 个字母、数字、_ 或 -；同车型只留第一辆；最多 32 辆
                        if not (0 < len(raw_name) < 24 and all(c < 128 and (chr(c).isalnum() or c in b"_-") for c in raw_name)):
                            state = "游戏不读：名字不合法"
                        elif raw_name.lower() in kept:
                            state = "游戏不读：车型重复"
                        elif len(kept) >= OCAR_MAX_CARS:
                            state = "游戏不读：超过 %d 辆" % OCAR_MAX_CARS
                        else:
                            kept.add(raw_name.lower())
                            state = "颜色 %d" % car[24] if car[25] & 1 else "车型自带颜色"
                        names.append("%s（%s）" % (model, state))
                    note = "  （耐久 %s，%s轮胎，%d 辆%s）" % (
                        OCAR_DURABILITY.get(durability, "第 %d 档，本脚本不认识" % durability),
                        "防弹" if fittings & 1 else "普通", cars, "：" + "、".join(names) if names else "")
            if tag not in KNOWN:
                note = "  （本脚本不认识，游戏会跳过或由新模块读取）"
            print("    %-4s %-8s v%d  载荷 %d 字节%s" % (tag, name, version, payload, note))
        for tag in KNOWN:
            if tag not in seen:
                print("    提示: 没有 %s（%s）块" % (tag, KNOWN[tag][0]))

    if problems:
        print("  结果: 未通过")
        for p in problems:
            print("    - " + p)
    else:
        print("  结果: 通过")
    print()
    return not problems


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    ok = True
    for path in sys.argv[1:]:
        try:
            ok = check(path) and ok
        except OSError as e:
            print("无法读取 %s: %s" % (path, e))
            ok = False
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
