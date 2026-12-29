#!/usr/bin/env python3
"""核对数据文件里写的任务代号（data/seller.ini 的 Mission、data/properties.ini 的 UnlockMission）
在安装的 main.scm 里是否真的存在，并列出脚本里全部的任务代号和任务名，供填写时查找。

用法:  python check_mission_keys.py <游戏目录> [--scm 路径] [--gxt 路径] [--seller 路径] [--properties 路径]

  <游戏目录>      里面有 data/main.scm 和 TEXT/american.gxt
  --scm           默认 <游戏目录>/data/main.scm
  --gxt           默认 <游戏目录>/TEXT/american.gxt；读不了就只列代号，不列任务名
  --seller        默认 本仓库 gamefiles/data/seller.ini
  --properties    默认 本仓库 gamefiles/data/properties.ini

代号的来历：脚本每通过一个任务就执行一次"登记任务通过"（指令 0318），后面跟 8 个字节的代号，
这个代号同时是任务名在 GXT 里的键。游戏把它交给 CGameHooks::MissionPassed，各模块拿它和数据
文件里写的代号比较（不分大小写）。所以数据文件里的代号必须是脚本里出现过的，否则那一项永远不解锁。

返回值: 0 全部对得上；1 有代号脚本里没有，或者还留着 TODO_ 占位；2 文件读不了。
"""
import os
import re
import struct
import sys

REGISTER_MISSION_PASSED = 0x0318
KEY = re.compile(rb"[A-Z0-9_]{2,8}")


def scm_keys(data):
    """脚本里所有 0318 后面的代号，按第一次出现的位置排序。"""
    found = {}
    opcode = struct.pack("<H", REGISTER_MISSION_PASSED)
    pos = data.find(opcode)
    while pos != -1:
        raw = data[pos + 2:pos + 10]
        if len(raw) == 8:
            text = raw.split(b"\0")[0]
            # 代号是大写字母、数字和下划线；不满 8 个字节的后面必须有结束符
            if KEY.fullmatch(text) and (len(text) == 8 or raw[len(text)] == 0):
                found.setdefault(text.decode("ascii"), pos)
        pos = data.find(opcode, pos + 1)
    return sorted(found, key=found.get)


def gxt_texts(data):
    """Vice City 的 GXT：{键: 文本}。格式不对时抛异常。"""
    if data[:4] != b"TABL":
        raise ValueError("不是 Vice City 格式的 GXT")
    size = struct.unpack_from("<I", data, 4)[0]
    texts = {}
    for i in range(size // 12):
        name, offset = struct.unpack_from("<8sI", data, 8 + i * 12)
        if name.split(b"\0")[0] != b"MAIN":
            offset += 8          # 其余的表在 TKEY 前面还有 8 个字节的表名
        if data[offset:offset + 4] != b"TKEY":
            raise ValueError("表 %r 里找不到 TKEY" % name)
        key_size = struct.unpack_from("<I", data, offset + 4)[0]
        keys = offset + 8
        tdat = keys + key_size
        if data[tdat:tdat + 4] != b"TDAT":
            raise ValueError("表 %r 里找不到 TDAT" % name)
        base = tdat + 8
        for k in range(key_size // 12):
            where, key = struct.unpack_from("<I8s", data, keys + k * 12)
            end = base + where
            while end + 1 < len(data) and data[end:end + 2] != b"\0\0":
                end += 2
            text = data[base + where:end].decode("utf-16-le", "replace")
            texts.setdefault(key.split(b"\0")[0].decode("ascii", "replace").upper(), text)
    return texts


def ini_keys(path, wanted):
    """[(小节, 键名, 代号, 行号)]：path 里名字在 wanted 中的那些 "键 = 值" 行。"""
    rows = []
    section = ""
    with open(path, encoding="utf-8-sig", errors="replace") as f:
        for lineno, line in enumerate(f, 1):
            line = line.split(";")[0].strip()
            if not line or line.startswith("#"):
                continue
            if line.startswith("["):
                section = line.strip("[]").strip()
                continue
            if "=" not in line:
                continue
            key, value = (part.strip() for part in line.split("=", 1))
            if key.lower() in wanted and value:
                rows.append((section, key, value, lineno))
    return rows


def main(argv):
    # 控制台的编码显示不了的字（中文、GXT 里的文字）换成 ?，不要因此中断
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(errors="replace")
    options = {}
    args = []
    rest = argv[1:]
    while rest:
        a = rest.pop(0)
        if a in ("--scm", "--gxt", "--seller", "--properties") and rest:
            options[a[2:]] = rest.pop(0)
        elif a.startswith("-"):
            print(__doc__)
            return 2
        else:
            args.append(a)
    if len(args) != 1:
        print(__doc__)
        return 2
    game = args[0]
    repo_data = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "gamefiles", "data")
    scm_path = options.get("scm", os.path.join(game, "data", "main.scm"))
    gxt_path = options.get("gxt", os.path.join(game, "TEXT", "american.gxt"))
    files = [(options.get("seller", os.path.join(repo_data, "seller.ini")), {"mission"}),
             (options.get("properties", os.path.join(repo_data, "properties.ini")), {"unlockmission"})]

    try:
        with open(scm_path, "rb") as f:
            keys = scm_keys(f.read())
    except OSError as e:
        print("错误: 读不了脚本 %s: %s" % (scm_path, e))
        return 2
    names = {}
    try:
        with open(gxt_path, "rb") as f:
            names = gxt_texts(f.read())
    except (OSError, ValueError, struct.error) as e:
        print("提示: 读不了 %s（%s），下面只列代号，不列任务名" % (gxt_path, e))

    print("脚本 %s 里登记过的任务代号，共 %d 个（按在脚本里出现的先后）:" % (scm_path, len(keys)))
    for k in keys:
        print("  %-8s  %s" % (k, names.get(k, "" if not names else "（GXT 里没有这个键，不当作任务代号）")))
    if not keys:
        print("  一个也没找到：这个文件不是带剧情任务的 main.scm")

    # 代号是在脚本的字节里搜出来的，碰巧长得像的数据也会被搜到。任务代号同时是任务名在 GXT 里的键，
    # 所以读到了 GXT 就只认 GXT 里有的那些。
    known = {k.upper() for k in keys if not names or k in names}
    errors = 0
    for path, wanted in files:
        if not os.path.isfile(path):
            print("提示: 没有 %s，跳过" % path)
            continue
        rows = ini_keys(path, wanted)
        print("%s: %d 处写了任务代号" % (path, len(rows)))
        for section, key, value, lineno in rows:
            if value.upper().startswith("TODO_"):
                errors += 1
                print("  错误: 第 %d 行 [%s] %s = %s 还是占位，换成上面列表里的真代号" % (lineno, section, key, value))
            elif value.upper() not in known:
                errors += 1
                print("  错误: 第 %d 行 [%s] %s = %s 脚本里没有这个代号，这一项永远不会解锁" % (lineno, section, key, value))
            else:
                print("  对得上: 第 %d 行 [%s] %s = %s  %s" % (lineno, section, key, value, names.get(value.upper(), "")))
    print("共 %d 个错误" % errors)
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
