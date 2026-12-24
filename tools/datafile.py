# -*- coding: utf-8 -*-
"""游戏读 data 目录下文本文件的规则，照 src/core/DataFile.h 逐步写成 Python。

check_properties.py 和 check_text.py 都用它，所以工具和游戏对同一个文件的判断一致。
游戏那边改了 DataFile.h，这里要跟着改。全部按字节处理，和游戏一样。
"""

MAX_LINE = 1023         # DataFile::Read: char line[1024]
BOM = b"\xef\xbb\xbf"


def trim(s):
    """DataFile::Trim：去掉两端的空格和制表符。"""
    return s.strip(b" \t")


def same(a, b):
    """DataFile::Same：不分大小写比较（只对 ASCII 字母）。"""
    return a.upper() == b.upper()


def read_lines(raw):
    """DataFile::Read 的逐行部分。

    返回 (lines, error)。lines 是 [(行号, 去掉两端空白后的内容)]，不含空行和以 # 开头的行。
    error 不为 None 时，游戏会整个文件作废；error 是 (行号, 原因)。
    """
    lines = []
    row = 1
    cur = bytearray()
    cr = False

    def emit():
        p = bytes(cur)
        if row == 1 and p.startswith(BOM):
            p = p[3:]
        p = trim(p)
        if p and not p.startswith(b"#"):
            lines.append((row, p))

    for c in raw:
        if c == 0 or (cr and c != 0x0A):
            return lines, (row, "有 NUL 字节，或者有不跟换行的回车符（文件可能存成了 UTF-16 或旧 Mac 格式）")
        if c == 0x0A:
            emit()
            cur = bytearray()
            row += 1
        elif c != 0x0D:
            if len(cur) == MAX_LINE:
                return lines, (row, "这一行超过 %d 字节" % MAX_LINE)
            cur.append(c)
        cr = c == 0x0D
    if cr:
        return lines, (row, "文件以单独的回车符结尾")
    if cur:
        emit()
    return lines, None


def read_sections(raw, inline_comments, begin, key, end, warn):
    """DataFile::ReadSections。

    begin(name, row) -> bool      一段开始；False 表示这一段不要
    key(key, value, row) -> bool  段里的一行；False 表示这个值不能用，整段丢弃
    end()                         一段完整结束（被丢弃的段不会调用）
    warn(row, text, dropped)      读取器自己报告的问题；dropped 为真表示有一段因此被丢弃
    返回 None 表示读到了文件末尾；否则是 (行号, 原因)，游戏会当作没有这个文件。
    """
    lines, error = read_lines(raw)
    OUTSIDE, OPEN, DROPPED = 0, 1, 2
    state = OUTSIDE
    for row, text in lines:
        if inline_comments:
            text = text.split(b";", 1)[0]
        text = trim(text)
        if not text or text.startswith(b";"):
            continue
        if text.startswith(b"["):
            if state == OPEN:
                end()
            state = DROPPED
            close = text.find(b"]")
            if close == -1:
                warn(row, "段名缺少 ]，这一段被丢弃", True)
                continue
            if begin(trim(text[1:close]), row):
                state = OPEN
            continue
        if state == OUTSIDE or b"=" not in text:
            warn(row, "既不是段名也不是 键 = 值，已跳过", False)
            continue
        if state == DROPPED:
            continue
        k, v = text.split(b"=", 1)
        if not key(trim(k), trim(v), row):
            state = DROPPED
    if error is not None:
        return error
    if state == OPEN:
        end()
    return None


def utf8_to_wide(src, capacity):
    """DataFile::Utf8ToWide。返回 (文字, 是否干净)。

    不是合法 UTF-8 的字节序列、超出 16 位的字符各变成一个 '?'；最多 capacity - 1 个字符。
    “干净”指没有任何替换，也没有被截断。
    """
    out = []
    clean = True
    i = 0
    n = len(src)
    while i < n and src[i] != 0:
        if len(out) + 1 >= capacity:
            clean = False
            break
        c = src[i]
        i += 1
        if c >= 0x80:
            more = 1 if 0xC2 <= c <= 0xDF else 2 if 0xE0 <= c <= 0xEF else 3 if 0xF0 <= c <= 0xF4 else 0
            valid = more != 0
            c &= 0x3F >> more
            k = 0
            while valid and k < more:
                if i < n and (src[i] & 0xC0) == 0x80:
                    c = (c << 6) | (src[i] & 0x3F)
                    i += 1
                else:
                    valid = False
                k += 1
            smallest = (0, 0x80, 0x800, 0x10000)[more]
            if not valid or c < smallest or c > 0xFFFF or 0xD800 <= c <= 0xDFFF:
                c = ord("?")
                clean = False
        out.append(chr(c))
    return "".join(out), clean
