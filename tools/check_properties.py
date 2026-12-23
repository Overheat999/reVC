# -*- coding: utf-8 -*-
"""检查 data/properties.ini（房产数据表）。

用法:  python check_properties.py <properties.ini 路径>

只读文件。解析步骤照着游戏里的读取代码（src/control/PropertyMgr.cpp）逐步写的：
按行顺序处理，一个值写错，这一段房产就整条丢弃。
退出码 0 = 没有会让条目被丢弃的错误，1 = 有。"警告"不影响加载。
"""
import sys

MAX_PROPERTIES = 16
MAX_RENT = 65535
MAX_NAME = 31
MAX_FILE_BYTES = 32 * 1024
DIGITS = "0123456789"
ID_CHARS = "abcdefghijklmnopqrstuvwxyz0123456789_"


def fnv1a(text):
    h = 2166136261
    for b in text.encode("ascii"):
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return h


def trim(s):
    """与游戏一致：去掉两端的空格、制表符，以及末尾的回车。"""
    i = 0
    while i < len(s) and s[i] in " \t":
        i += 1
    j = len(s)
    while j > i and s[j - 1] in " \t\r":
        j -= 1
    return s[i:j]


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
            "namezh": None, "nameen": None}


def apply_key(sec, key, value):
    """返回 (是否可用, 说明)。说明非空且可用时是警告。"""
    k = key.lower()
    if k in ("namezh", "nameen"):
        sec[k] = value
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
        if len(value.encode("utf-8")) >= 9:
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
        return True, "不认识的键 %s，已忽略" % key
    return True, ""


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    raw = open(sys.argv[1], "rb").read()
    if len(raw) >= MAX_FILE_BYTES - 1:
        print("错误: 文件达到 32 KB 上限，游戏会整个忽略它")
        return 1
    try:
        text = raw.decode("utf-8-sig")
    except UnicodeDecodeError as e:
        print("错误: 文件不是 UTF-8 编码 (%s)。中文名称会显示成乱码" % e)
        return 1

    errors = warnings = 0
    done = []          # 写完整、等待最终检查的段
    cur = None
    cur_ok = False
    for lineno, line in enumerate(text.split("\n"), 1):
        line = trim(line.split(";", 1)[0])
        if line == "" or line.startswith("#"):
            continue
        if line.startswith("["):
            if cur is not None and cur_ok:
                done.append(cur)
            close = line.find("]")
            name = trim(line[1:close]) if close != -1 else ""
            cur_ok = close != -1 and 1 <= len(name) <= 15 and all(c in ID_CHARS for c in name)
            cur = new_section(name, lineno)
            if not cur_ok:
                print("错误 第 %d 行: 段名只能用 1 到 15 个小写字母、数字、下划线，这一条会被丢弃: %s" % (lineno, line))
                errors += 1
            continue
        if cur is None or "=" not in line:
            print("警告 第 %d 行: 既不是段名也不是 键 = 值，已忽略" % lineno)
            warnings += 1
            continue
        if not cur_ok:
            continue
        key, value = line.split("=", 1)
        ok, note = apply_key(cur, trim(key), trim(value))
        if not ok:
            print("错误 [%s] 第 %d 行: %s。这一条会被丢弃" % (cur["id"], lineno, note))
            errors += 1
            cur_ok = False
        elif note:
            print("警告 [%s] 第 %d 行: %s" % (cur["id"], lineno, note))
            warnings += 1
    if cur is not None and cur_ok:
        done.append(cur)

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
            print("错误 [%s]（第 %d 行）: %s。这一条会被丢弃" % (s["id"], s["line"], problem))
            errors += 1
            continue
        kept.append(s)

        for name_key in ("namezh", "nameen"):
            v = s[name_key]
            if v is not None and len(v) > MAX_NAME:
                print("警告 [%s]: %s 超过 %d 个字，多出的部分不显示" % (s["id"], name_key, MAX_NAME))
                warnings += 1
            if v is not None and "~" in v:
                print("警告 [%s]: %s 里的 ~ 会被换成空格" % (s["id"], name_key))
                warnings += 1
        if not s["namezh"] and not s["nameen"]:
            print("警告 [%s]: 没有名称，游戏里会显示 ID" % s["id"])
            warnings += 1
        if not s["savepoint"] and s["rent"] == 0 and s["facility"] == "":
            print("警告 [%s]: 没有存档点、租金和设施，买了没有任何功能" % s["id"])
            warnings += 1
        if s["rent"] > 0 and 0 < s["rentcap"] < s["rent"]:
            print("警告 [%s]: RentCap 小于 Rent，游戏会按 Rent 当上限" % s["id"])
            warnings += 1
        print("通过 [%s]  价格 %d  存档点 %s  租金 %d/日  解锁任务 %s  设施 %s  存档哈希 %08X" % (
            s["id"], s["price"], "有" if s["savepoint"] else "无", s["rent"],
            s["unlock"] or "无", s["facility"] or "无", h))

    if not any(s["facility"] == "hangar" for s in kept):
        print("提示: 没有任何房产带 Facility = hangar，游戏里机库不可用")
    print("共 %d 条可用，%d 个错误，%d 个警告" % (len(kept), errors, warnings))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
