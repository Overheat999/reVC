# -*- coding: utf-8 -*-
"""检查 data/properties.ini（房产数据表）。

用法:  python check_properties.py <properties.ini 路径>

只读文件。文件怎么分行、分段，用的是 datafile.py（照游戏的 DataFile.h 写的）；
每个键的规则照 src/control/PropertyMgr.cpp 写：一个值写错，这一段房产整条丢弃，其余照常。
退出码 0 = 没有会让条目被丢弃的错误，1 = 有。"警告"不影响加载。
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import datafile

MAX_PROPERTIES = 16
MAX_RENT = 65535
MAX_NAME = 32           # PropertyMgr.cpp MAX_NAME，含结尾
DIGITS = "0123456789"
ID_CHARS = "abcdefghijklmnopqrstuvwxyz0123456789_"


def fnv1a(text):
    h = 2166136261
    for b in text.encode("ascii"):
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return h


def parse_numbers(s, count):
    """count 个十进制小数，用空格、制表符或逗号隔开；不接受指数写法。"""
    i = 0
    out = []
    for k in range(count):
        start = i
        while i < len(s) and s[i] in " \t,":
            i += 1
        if k > 0 and i == start:
            return None
        negative = False
        if i < len(s) and s[i] in "+-":
            negative = s[i] == "-"
            i += 1
        value = 0.0
        digits = 0
        while i < len(s) and s[i] in DIGITS:
            value = value * 10.0 + int(s[i])
            i += 1
            digits += 1
        if i < len(s) and s[i] == ".":
            i += 1
            scale = 0.1
            while i < len(s) and s[i] in DIGITS:
                value += int(s[i]) * scale
                scale *= 0.1
                i += 1
                digits += 1
        if digits == 0 or digits > 12 or value > 100000.0:
            return None
        out.append(-value if negative else value)
    while i < len(s) and s[i] in " \t":
        i += 1
    return out if i == len(s) else None


def parse_count(s, maximum):
    if not s or len(s) > 9 or any(c not in DIGITS for c in s):
        return None
    v = int(s)
    return v if v <= maximum else None


def new_section(name, line):
    return {"id": name, "line": line, "price": None, "buypos": False, "savepoint": False, "rent": 0,
            "rentcap": 0, "rentpos": False, "unlock": "", "facility": "", "bay": False, "menu": False,
            "namezh": None, "nameen": None, "nameclean": True}


def apply_key(sec, key, raw_value):
    """key、raw_value 是字节串。返回 (是否可用, 说明)。说明非空且可用时是警告。"""
    k = key.decode("latin-1").lower()
    value = raw_value.decode("latin-1")     # 数字和标识符只看 ASCII；名称另外解码
    if k in ("namezh", "nameen"):
        text, clean = datafile.utf8_to_wide(raw_value, MAX_NAME)
        sec[k] = text
        if not clean:
            sec["nameclean"] = False
    elif k == "price":
        sec["price"] = parse_count(value, 99999999)
        if sec["price"] is None:
            return False, "Price 要写 0 到 99999999 的整数"
    elif k == "buypos":
        if parse_numbers(value, 3) is None:
            return False, "BuyPos 要写三个数 x y z"
        sec["buypos"] = True
    elif k == "savepoint":
        v = parse_count(value, 1)
        if v is None:
            return False, "SavePoint 只能是 0 或 1"
        sec["savepoint"] = v != 0
    elif k == "rent":
        v = parse_count(value, MAX_RENT)
        if v is None:
            return False, "Rent 要写 0 到 %d 的整数" % MAX_RENT
        sec["rent"] = v
    elif k == "rentcap":
        v = parse_count(value, MAX_RENT)
        if v is None:
            return False, "RentCap 要写 0 到 %d 的整数" % MAX_RENT
        sec["rentcap"] = v
    elif k == "rentpos":
        if value == "":
            return True, ""
        if parse_numbers(value, 3) is None:
            return False, "RentPos 要写三个数 x y z"
        sec["rentpos"] = True
    elif k == "unlockmission":
        if len(raw_value) >= 9:
            return False, "UnlockMission 最长 8 个字符（任务的 GXT 键）"
        sec["unlock"] = value
    elif k == "facility":
        if value == "" or value.lower() == "none":
            sec["facility"] = ""
        elif value.lower() == "hangar":
            sec["facility"] = "hangar"
        else:
            return False, "Facility 只能是 hangar 或不写"
    elif k == "hangarbay":
        if parse_numbers(value, 4) is None:
            return False, "HangarBay 要写四个数 x y z 朝向"
        sec["bay"] = True
    elif k == "hangarmenu":
        if parse_numbers(value, 3) is None:
            return False, "HangarMenu 要写三个数 x y z"
        sec["menu"] = True
    else:
        return True, "不认识的键 %s，已忽略" % key.decode("latin-1")
    return True, ""


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    raw = open(sys.argv[1], "rb").read()

    count = {"errors": 0, "warnings": 0}
    done = []          # 写完整、等待最终检查的段
    cur = [None]

    def error(text):
        print("错误 " + text)
        count["errors"] += 1

    def warning(text):
        print("警告 " + text)
        count["warnings"] += 1

    def begin(name, row):
        text = name.decode("latin-1")
        if not (1 <= len(text) <= 15 and all(c in ID_CHARS for c in text)):
            error("第 %d 行: 段名只能用 1 到 15 个小写字母、数字、下划线，这一条会被丢弃: [%s]" % (row, text))
            return False
        cur[0] = new_section(text, row)
        return True

    def key(k, v, row):
        ok, note = apply_key(cur[0], k, v)
        if not ok:
            error("[%s] 第 %d 行: %s。这一条会被丢弃" % (cur[0]["id"], row, note))
        elif note:
            warning("[%s] 第 %d 行: %s" % (cur[0]["id"], row, note))
        return ok

    failed = datafile.read_sections(raw, True, begin, key, lambda: done.append(cur[0]),
                                    lambda row, text, dropped: (error if dropped else warning)("第 %d 行: %s" % (row, text)))
    if failed is not None:
        print("错误 第 %d 行: %s。游戏会当作没有这个文件：没有任何房产，机库不可用" % failed)
        return 1

    kept = []
    for s in done:
        problem = None
        if s["price"] is None or not s["buypos"]:
            problem = "Price 和 BuyPos 必填"
        elif s["rent"] > 0 and not s["rentpos"]:
            problem = "Rent 大于 0 时必须写 RentPos"
        elif s["facility"] == "hangar" and not (s["bay"] and s["menu"]):
            problem = "Facility = hangar 时必须写 HangarBay 和 HangarMenu"
        elif len(kept) >= MAX_PROPERTIES:
            problem = "超过 %d 处上限" % MAX_PROPERTIES
        h = fnv1a(s["id"])
        for other in kept:
            if problem is not None:
                break
            if fnv1a(other["id"]) == h:
                problem = "ID 与 [%s] 重复或哈希冲突，请换一个 ID" % other["id"]
            elif s["facility"] == "hangar" and other["facility"] == "hangar":
                problem = "机库已经属于 [%s]，只能有一处房产带机库" % other["id"]
        if problem is not None:
            error("[%s]（第 %d 行）: %s。这一条会被丢弃" % (s["id"], s["line"], problem))
            continue
        kept.append(s)

        if not s["nameclean"]:
            warning("[%s]: 名称超过 %d 个字，或者不是 UTF-8 编码；多出的部分不显示，认不出的字节显示成 ?"
                    % (s["id"], MAX_NAME - 1))
        for name_key in ("namezh", "nameen"):
            if s[name_key] is not None and any(c == "~" or ord(c) < 32 or ord(c) == 127 for c in s[name_key]):
                warning("[%s]: %s 里的 ~ 和制表符之类的控制字符会被换成空格" % (s["id"], name_key))
        if not s["namezh"] and not s["nameen"]:
            warning("[%s]: 没有名称，游戏里会显示 ID" % s["id"])
        if not s["savepoint"] and s["rent"] == 0 and s["facility"] == "":
            warning("[%s]: 没有存档点、租金和设施，买了没有任何功能" % s["id"])
        if s["rent"] > 0 and 0 < s["rentcap"] < s["rent"]:
            warning("[%s]: RentCap 小于 Rent，游戏会按 Rent 当上限" % s["id"])
        print("通过 [%s]  价格 %d  存档点 %s  租金 %d/日  解锁任务 %s  设施 %s  存档哈希 %08X" % (
            s["id"], s["price"], "有" if s["savepoint"] else "无", s["rent"],
            s["unlock"] or "无", s["facility"] or "无", h))

    if not any(s["facility"] == "hangar" for s in kept):
        print("提示: 没有任何房产带 Facility = hangar，游戏里机库不可用")
    print("共 %d 条可用，%d 个错误，%d 个警告" % (len(kept), count["errors"], count["warnings"]))
    return 1 if count["errors"] else 0


if __name__ == "__main__":
    sys.exit(main())
