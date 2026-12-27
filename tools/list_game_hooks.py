# -*- coding: utf-8 -*-
"""列出模块接线表：哪个模块的哪个函数在哪个阶段运行、按什么顺序。

用法:  python list_game_hooks.py [工程根目录] [-D 宏名]... [-U 宏名]...
       工程根目录默认是当前目录。

读 src/core/GameModules.cpp，并按 src/core/config.h 逐行求值条件编译（含嵌套、#undef），
所以列出的就是这次构建真正会运行的行。只读文件。

config.h 之外由构建系统给出的宏，脚本默认按 Win64 + D3D9 + librw + OpenAL 的构建来设：
_WIN32 _WIN64 LIBRW RW_D3D9 AUDIO_OAL。别的构建用 -D 加、-U 去，例如发行版：-D MASTER。

表里有重复行、阶段名不认识、或者找不到某张表时，退出码为 1。
"""
import os
import re
import sys

STAGES = [
    ("GAMESTAGE_LOAD_DATA", "读数据文件（CGame::Initialise：启动，以及 PC 上从菜单开新游戏）"),
    ("GAMESTAGE_RESET", "清掉上一局留下的状态（Initialise、重开、读档开头）；之后紧接存档块的重置"),
    ("GAMESTAGE_SESSION_START", "一局开始（世界已建好；Initialise 里此时还没有玩家）"),
    ("GAMESTAGE_WORLD_READY", "玩家已存在（脚本跑过第一帧，或存档已读完）"),
    ("GAMESTAGE_AFTER_LOAD", "存档刚读完（脚本还没运行；早于这一局的“一局开始”）"),
    ("GAMESTAGE_UPDATE", "每帧（未暂停时；回放期间也运行）"),
    ("GAMESTAGE_SESSION_END", "一局结束（世界即将清空）"),
    ("GAMESTAGE_SHUTDOWN", "释放资源（CGame::ShutDown：退出，以及 PC 上从菜单开新游戏）"),
    ("GAMESTAGE_REPLAY_STORE", "进回放，引擎复制对象池之前"),
    ("GAMESTAGE_REPLAY_STORED", "进回放，引擎复制完自己的状态之后"),
    ("GAMESTAGE_REPLAY_RESTORE", "出回放"),
    ("GAMESTAGE_DEBUG_MENU", "注册调试菜单（程序启动时一次）"),
]
TABLES = [
    ("g_aMissionPassedHooks", "信号：任务通过"),
    ("g_aPedKilledHooks", "信号：行人被击杀"),
    ("g_aVehicleDestroyedHooks", "信号：载具炸毁"),
    ("g_aPlayerDownHooks", "信号：玩家死亡、被捕或关键任务失败"),
    ("g_aAreaChangedHooks", "信号：玩家所在区域变化"),
    ("g_aTaskEndedHooks", "信号：一个任务结束"),
    ("g_aRuntimeVehicleOwners", "不进存档的载具，由谁认领"),
    ("g_aRuntimeObjectOwners", "不进存档的物体，由谁认领"),
    ("g_aRuntimePickupOwners", "不进存档的拾取物，由谁认领"),
    ("g_aRuntimeRadarBlipOwners", "不进存档的雷达标记，由谁认领"),
]
BUILD_MACROS = ("_WIN32", "_WIN64", "LIBRW", "RW_D3D9", "AUDIO_OAL")

DIRECTIVE = re.compile(r"\s*#\s*(ifdef|ifndef|if|elif|else|endif|define|undef)\b(.*)")


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    return [re.sub(r"//.*", "", line) for line in text.replace("\r\n", "\n").split("\n")]


def evaluate(cond, macros):
    """#if 表达式：defined、数值宏、! && || == != 比较。认不出的名字按 0 算，和预处理器一样。"""
    expr = re.sub(r"defined\s*\(\s*(\w+)\s*\)|defined\s+(\w+)",
                  lambda m: " True " if (m.group(1) or m.group(2)) in macros else " False ", cond)

    def value(m):
        name = m.group(0)
        if name in ("True", "False", "and", "or", "not"):
            return name
        text = macros.get(name, "0").strip()
        for _ in range(8):           # 宏的值是另一个宏
            if text in macros and text != name:
                text = macros[text].strip()
        return text if re.fullmatch(r"-?\d+", text) else "0"

    expr = expr.replace("&&", " and ").replace("||", " or ")
    expr = re.sub(r"!(?!=)", " not ", expr)
    expr = re.sub(r"\b[A-Za-z_]\w*\b", value, expr)
    try:
        return bool(eval(expr, {"__builtins__": {}}, {}))
    except Exception:
        raise SystemExit("看不懂的条件: #if %s" % cond.strip())


def preprocess(lines, macros, collect):
    """按条件编译取舍各行。collect 为真时一并处理 #define / #undef（用于 config.h）。"""
    out, stack, active = [], [], True
    for line in lines:
        m = DIRECTIVE.match(line)
        if not m:
            if active:
                out.append(line)
            continue
        kind, rest = m.group(1), m.group(2)
        if kind in ("ifdef", "ifndef", "if"):
            if not active:
                value = False
            elif kind == "ifdef":
                value = rest.split()[0] in macros
            elif kind == "ifndef":
                value = rest.split()[0] not in macros
            else:
                value = evaluate(rest, macros)
            stack.append((active, value))
            active = active and value
        elif kind == "elif":
            parent, taken = stack.pop()
            value = parent and (not taken) and evaluate(rest, macros)
            stack.append((parent, taken or value))
            active = parent and value
        elif kind == "else":
            parent, taken = stack.pop()
            stack.append((parent, True))
            active = parent and not taken
        elif kind == "endif":
            active = stack.pop()[0]
        elif collect and active:
            parts = rest.split(None, 1)
            if not parts:
                continue
            name = parts[0].split("(")[0]
            if kind == "define":
                macros[name] = parts[1] if len(parts) > 1 else ""
            else:
                macros.pop(name, None)
    if stack:
        raise SystemExit("#if 和 #endif 没有配对")
    return out


def read(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        return strip_comments(f.read())


def main(argv):
    root = "."
    macros = {name: "1" for name in BUILD_MACROS}
    args = list(argv)
    while args:
        a = args.pop(0)
        if a in ("-h", "--help"):
            print(__doc__)
            return 0
        if a in ("-D", "-U"):
            if not args:
                raise SystemExit("%s 后面要跟宏名" % a)
            name = args.pop(0)
            if a == "-D":
                macros[name] = "1"
            else:
                macros.pop(name, None)
        elif a.startswith("-D") or a.startswith("-U"):
            if a[1] == "D":
                macros[a[2:]] = "1"
            else:
                macros.pop(a[2:], None)
        elif a.startswith("-"):
            raise SystemExit("不认识的参数 %s（-h 看用法）" % a)
        else:
            root = a
    core = os.path.join(root, "src", "core")
    for name in ("config.h", "GameModules.cpp"):
        if not os.path.isfile(os.path.join(core, name)):
            raise SystemExit("找不到 %s：参数应为工程根目录（里面有 src 文件夹的那一层）" % os.path.join(core, name))

    preprocess(read(os.path.join(core, "config.h")), macros, True)
    lines = preprocess(read(os.path.join(core, "GameModules.cpp")), macros, False)

    problems = []
    rows = {}
    for line in lines:
        m = re.match(r"\s*\{\s*(GAMESTAGE_\w+)\s*,\s*([\w:]+)\s*\}", line)
        if m and m.group(2) != "nil":
            rows.setdefault(m.group(1), []).append(m.group(2))
    known = {name for name, _ in STAGES}
    for stage in rows:
        if stage not in known:
            problems.append("阶段 %s 不在本脚本的清单里（GameHooks.h 新加了阶段的话，请同步本脚本）" % stage)
    total = 0
    for stage, meaning in STAGES:
        fns = rows.get(stage, [])
        total += len(fns)
        print("%s  %s" % (stage.replace("GAMESTAGE_", ""), meaning))
        for i, fn in enumerate(fns, 1):
            print("    %2d. %s" % (i, fn))
        if not fns:
            print("        （没有模块）")
        for fn in sorted(set(fns)):
            if fns.count(fn) > 1:
                problems.append("%s 在 %s 里出现了 %d 次" % (fn, stage, fns.count(fn)))
    print()

    current = None
    tables = {}
    for line in lines:
        m = re.match(r"const \w+ (g_a\w+)\[\] = \{", line)
        if m:
            current = m.group(1)
            tables[current] = []
            continue
        if line.startswith("};"):
            current = None
        elif current and current != "g_aGameStageHooks":
            m = re.match(r"\s*([\w:]+)\s*,?\s*$", line)
            if m and m.group(1) != "nil":
                tables[current].append(m.group(1))
    for name, meaning in TABLES:
        fns = tables.get(name)
        if fns is None:
            problems.append("没有找到表 %s" % name)
            continue
        total += len(fns)
        print("%s（%s）" % (meaning, name))
        for fn in fns:
            print("        %s" % fn)
        if not fns:
            print("        （没有模块）")
        for fn in sorted(set(fns)):
            if fns.count(fn) > 1:
                problems.append("%s 在 %s 里出现了 %d 次" % (fn, name, fns.count(fn)))

    names = []
    inside = False
    for line in lines:
        if re.match(r"const \w+ g_aGameTasks\[\] = \{", line):
            inside = True
        elif line.startswith("};"):
            inside = False
        elif inside:
            m = re.match(r'\s*\{\s*"([\w.]+)"', line)
            if m:
                names.append(m.group(1))
    print("任务（g_aGameTasks）")
    for name in names:
        print("        %s" % name)
    if not names:
        print("        （没有任务）")
    for name in sorted(set(names)):
        if names.count(name) > 1:
            problems.append("任务 %s 在 g_aGameTasks 里出现了 %d 次" % (name, names.count(name)))
    print()
    print("共 %d 行生效" % total)
    for p in problems:
        print("问题: " + p)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
