# -*- coding: utf-8 -*-
"""检查 data/text.ini（本分支的中英文本表），并和代码里用到的键对账。

用法:  python check_text.py [text.ini 路径] [--root 工程根目录]
       不写路径时检查 <工程根目录>/gamefiles/data/text.ini；工程根目录默认是本脚本的上一层。

只读文件。文件怎么分行、分段，用的是 datafile.py（照游戏的 DataFile.h 写的）；
每条文本的规则照 src/text/ForkText.cpp 写。检查四件事：

1. 游戏不会显示的文本：不是 UTF-8、有控制字符、~ 不成对、~k~ 后面不是 ~按键名~、
   两个记号之间单独夹一个 k 或 1（或者只有 {0}）、{0} 写在记号里面、算上数字超过 127 个字。
   这样的一句会被游戏略去，改显示另一种语言；两种都不能用，整条丢弃。
   键名不合规或重复的条目也会被丢弃。
2. 中英两句的记号不一致（~1~、~k~~按键名~、{0} 这些，少了会显示错）。
3. 显示上要留意的写法：以 * 开头的文本不显示；以颜色记号结尾的文本结尾可能多画一个符号；
   é、· 这类字符走原版字库，显示出来可能是别的字形；zh 里有非英文字符却没有汉字，多半是文件没存成 UTF-8。
4. 和代码对账：代码用到而表里没有的键（游戏里会直接显示键名），表里有而代码没用的键。
   代码里的键都写成完整的字符串字面量，例如 "hangar.title"；脚本按这个约定在 src 里找，
   只认表里已经出现过的前缀（hangar、phone ……）。新开一个前缀时，表里先有一条它才认得。

退出码 0 = 没有错误，1 = 有。"警告"不影响加载。
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import datafile

MAX_TEXTS = 256         # ForkText.h
MAX_KEY_CHARS = 40
MAX_TEXT_CHARS = 128
POOL_CHARS = 24 * 1024
NUMBER_CHARS = 11       # ForkText.cpp
KEY_CHARS = "abcdefghijklmnopqrstuvwxyz0123456789_."
COLOUR_TOKENS = set("rgbywhlptoqaBGHRSYW")   # 单字母的颜色记号，中英不一致只算警告


def control_names(root):
    """游戏认得的按键名，按 src/core/ControllerConfig.cpp 里登记的顺序。找不到源码时返回 None。"""
    path = os.path.join(root, "src", "core", "ControllerConfig.cpp")
    if not os.path.isfile(path):
        return None
    with open(path, encoding="utf-8", errors="replace") as f:
        names = re.findall(r"^\s*SETACTIONNAME\((\w+)\);", f.read(), flags=re.M)
    return names or None


def control_name_length(text, names):
    """照 ForkText.cpp 的 ControlNameLength：text 开头是哪个按键名（第一个匹配的），返回它的长度；没有则 0。"""
    if names is None:
        m = re.match(r"[A-Z0-9_]+", text)     # 没有源码可查时只看形状
        return len(m.group(0)) if m else 0
    for name in names:
        if text.startswith(name):
            return len(name)
    return 0


def problem(text, names):
    """照 ForkText.cpp 的 Problem：这句话游戏不能用的原因，能用则返回 None。"""
    length = numbers = 0
    after_token = False     # 前面已经有一个记号结束
    plain = 0               # 那之后的普通字符数（{0} 不算）
    last_plain = ""
    holes = 0               # 那之后的 {0} 个数
    i = 0
    while i < len(text):
        c = text[i]
        if ord(c) < 32 or ord(c) == 127:
            return "有控制字符（比如制表符）"
        if c != "~":
            if text[i:i + 3] == "{0}":
                holes += 1
                length += 3
                i += 3
            else:
                plain += 1
                last_plain = c
                length += 1
                i += 1
            continue

        if after_token:
            lone = plain == 1 and last_plain in ("k", "1")
            if holes == 0 and lone:
                return "两个记号之间单独夹了一个 k 或 1，游戏会把它连同两边的 ~ 读成 ~k~ 或 ~1~"
            if holes != 0 and (lone or plain == 0):
                return "两个记号之间的 {0} 旁边要有别的字（不能什么都没有，也不能只有一个 k 或 1）"

        close = text.find("~", i + 1)
        if close == -1:
            return "~ 不成对"
        if close == i + 2 and text[i + 1] == "k":
            name = close + 2
            name_length = control_name_length(text[name:], names) if text[close + 1:close + 2] == "~" else 0
            if name_length == 0 or text[name + name_length:name + name_length + 1] != "~":
                return "~k~ 后面要紧跟 ~按键名~，按键名要是游戏认得的（例如 ~k~~PED_ANSWER_PHONE~）"
            close = name + name_length
        else:
            if "{" in text[i + 1:close]:
                return "{0} 不能写在 ~ 记号里面"
            if close == i + 2 and text[i + 1] == "1":
                numbers += 1
        length += close - i + 1
        i = close + 1
        after_token = True
        plain = 0
        holes = 0
    if length + numbers * (NUMBER_CHARS - 3) > MAX_TEXT_CHARS - 1:
        return "算上要填进去的数字超过 %d 个字" % (MAX_TEXT_CHARS - 1)
    return None


def tokens(text):
    """一句话里的记号：~...~ 和 {0}。返回 (影响内容的记号, 颜色记号)。"""
    hard, soft = [], []
    for t in re.findall(r"~[^~]*~|\{0\}", text):
        if t.startswith("~") and len(t) == 3 and t[1] in COLOUR_TOKENS:
            soft.append(t)
        else:
            hard.append(t)
    return sorted(hard), sorted(soft)


def load(raw, error, warning, names=None):
    """照 CForkText::Load 读。返回 {键: (zh, en, 行号)}，或 None（整个文件作废）。"""
    table = {}
    pool = [1]
    cur = {}

    def read_text(value, lang, row):
        if cur[lang] is not None:
            error("[%s] 第 %d 行: %s 写了两次，游戏只看第一行" % (cur["key"], row, lang))
            return
        text, clean = datafile.utf8_to_wide(value, MAX_TEXT_CHARS)
        why = problem(text, names) if clean else "不是 UTF-8 编码，或者超过 %d 个字" % (MAX_TEXT_CHARS - 1)
        if why is not None:
            error("[%s] 第 %d 行: %s。游戏会略去这一句 %s，改显示另一种语言" % (cur["key"], row, why, lang))
            text = ""
        cur[lang] = text

    def begin(name, row):
        text = name.decode("latin-1")
        if not (1 <= len(text) < MAX_KEY_CHARS and all(c in KEY_CHARS for c in text)):
            error("第 %d 行: 键名只能用 1 到 %d 个小写字母、数字、下划线和点，这一条会被丢弃: [%s]" % (row, MAX_KEY_CHARS - 1, text))
            return False
        if text in table:
            error("第 %d 行: 键 [%s] 重复（第 %d 行已有），后面这一条会被丢弃" % (row, text, table[text][2]))
            return False
        cur.clear()
        cur.update({"key": text, "row": row, "zh": None, "en": None})
        return True

    def key(k, v, row):
        name = k.decode("latin-1").lower()
        if name in ("zh", "en"):
            read_text(v, name, row)
        else:
            warning("[%s] 第 %d 行: 不认识的键 %s，已跳过（只认 zh 和 en）" % (cur["key"], row, k.decode("latin-1")))
        return True

    def end():
        zh, en = cur["zh"] or "", cur["en"] or ""
        if not zh and not en:
            error("[%s]（第 %d 行）: 没有任何可用的文本，这一条会被丢弃" % (cur["key"], cur["row"]))
            return
        need = (len(zh) + 1 if zh else 0) + (len(en) + 1 if en else 0)
        if len(table) >= MAX_TEXTS or pool[0] + need > POOL_CHARS:
            error("[%s]（第 %d 行）: 文本表满了（最多 %d 条、共 %d 个字），这一条会被丢弃"
                  % (cur["key"], cur["row"], MAX_TEXTS, POOL_CHARS))
            return
        pool[0] += need
        table[cur["key"]] = (zh, en, cur["row"])

    failed = datafile.read_sections(raw, False, begin, key, end,
                                    lambda row, text, dropped: (error if dropped else warning)("第 %d 行: %s" % (row, text)))
    if failed is not None:
        error("第 %d 行: %s。游戏会当作没有这个文件，所有文本显示成键名" % failed)
        return None
    return table


def keys_in_code(src_root, groups):
    """src 里写成字符串字面量、看起来是文本键的名字：{键: [文件:行]}。"""
    literal = re.compile(r'"([a-z][a-z0-9_]*(?:\.[a-z0-9_]+)+)"')
    found = {}
    for dirpath, _, names in os.walk(src_root):
        for name in sorted(names):
            if not name.endswith((".cpp", ".h", ".inc")):
                continue
            path = os.path.join(dirpath, name)
            with open(path, encoding="utf-8", errors="replace") as f:
                for lineno, line in enumerate(f, 1):
                    if line.lstrip().startswith("#include"):
                        continue
                    for m in literal.finditer(line):
                        k = m.group(1)
                        if k.split(".")[0] in groups:
                            found.setdefault(k, []).append("%s:%d" % (os.path.relpath(path, src_root).replace(os.sep, "/"), lineno))
    return found


def main(argv):
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    path = None
    args = list(argv)
    while args:
        a = args.pop(0)
        if a in ("-h", "--help"):
            print(__doc__)
            return 0
        if a == "--root":
            if not args:
                print("--root 后面要跟工程根目录")
                return 2
            root = args.pop(0)
        elif a.startswith("-"):
            print("不认识的参数 %s（-h 看用法）" % a)
            return 2
        else:
            path = a
    if path is None:
        path = os.path.join(root, "gamefiles", "data", "text.ini")
    if not os.path.isfile(path):
        print("找不到 %s" % path)
        return 2

    count = {"errors": 0, "warnings": 0}

    def error(text):
        print("错误 " + text)
        count["errors"] += 1

    def warning(text):
        print("警告 " + text)
        count["warnings"] += 1

    names = control_names(root)
    if names is None:
        print("提示: 找不到 src/core/ControllerConfig.cpp，~k~ 后面的按键名只检查了写法，没有核对是否存在")
    with open(path, "rb") as f:
        table = load(f.read(), error, warning, names)
    if table is None:
        return 1

    for k in sorted(table, key=lambda k: table[k][2]):
        zh, en, row = table[k]
        if zh and en:
            (zh_hard, zh_soft), (en_hard, en_soft) = tokens(zh), tokens(en)
            if zh_hard != en_hard:
                error("[%s]（第 %d 行）: 中英两句的记号不一致: zh %s，en %s"
                      % (k, row, " ".join(zh_hard) or "无", " ".join(en_hard) or "无"))
            elif zh_soft != en_soft:
                warning("[%s]（第 %d 行）: 中英两句的颜色记号不一致: zh %s，en %s"
                        % (k, row, " ".join(zh_soft) or "无", " ".join(en_soft) or "无"))
        elif not en:
            warning("[%s]（第 %d 行）: 没有英文，英文界面下也会显示中文" % (k, row))
        if zh and any(ord(c) > 0x7F for c in zh) and not any(ord(c) >= 0x2E80 for c in zh):
            warning("[%s]（第 %d 行）: zh 里有非英文字符却没有汉字，文件是不是没存成 UTF-8" % (k, row))
        for lang, text in (("zh", zh), ("en", en)):
            if text.startswith("*"):
                warning("[%s]（第 %d 行）: %s 以 * 开头，游戏不会显示这句话" % (k, row, lang))
            if re.search(r"~[^~1]~$|~[^~]{2,}~$", text):
                warning("[%s]（第 %d 行）: %s 以记号结尾，游戏在句末可能多画一个符号；把记号挪到句子前面" % (k, row, lang))
            odd = sorted({c for c in text if 0x80 <= ord(c) <= 0xFF})
            if odd:
                warning("[%s]（第 %d 行）: %s 里的 %s 走原版字库，显示出来可能是别的字形"
                        % (k, row, lang, " ".join(odd)))

    src_root = os.path.join(root, "src")
    if os.path.isdir(src_root):
        groups = {k.split(".")[0] for k in table} - {"gxt"}
        used = keys_in_code(src_root, groups)
        for k in sorted(used):
            if k not in table:
                error("代码用到的键 [%s] 表里没有，游戏里会显示键名（%s）" % (k, "、".join(used[k][:3])))
        for k in sorted(table, key=lambda k: table[k][2]):
            if k not in used and not k.startswith("gxt."):
                warning("[%s]（第 %d 行）: 代码里没有用到这个键" % (k, table[k][2]))
        print("对账: 代码用到 %d 个键，表里 %d 条（其中 gxt.* %d 条不参与对账）"
              % (len(used), len(table), sum(1 for k in table if k.startswith("gxt."))))
    else:
        print("提示: 找不到 %s，没有和代码对账" % src_root)

    print("共 %d 条可用，%d 个错误，%d 个警告" % (len(table), count["errors"], count["warnings"]))
    return 1 if count["errors"] else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
