#!/usr/bin/env python3
"""检查 TClient 的 TCLocalize 词条是否都有简体中文翻译。

v1.7.8.62 发布后玩家反馈 ME 页 Steam 区块显示英文原文。根因不是渲染或编码，
而是源码里的 `TCLocalize("...")` 在 `data/tclient/languages/simplified_chinese.txt`
里根本没有对应条目——漏翻译在编译、testrunner 和发布链上都看不出来。

因此把检查前移到发布前：新增词条必须同时补词典，否则 preflight 失败。

用法:
    python check_translations.py [--repo <repo_root>]
    python check_translations.py --list          # 只列出缺失项

退出码: 0 = 全部已有翻译, 1 = 有缺失
"""
import argparse
import csv
import io
import re
import sys
from collections import Counter
from pathlib import Path

LANG_RELPATH = Path("data/tclient/languages/simplified_chinese.txt")
TRADITIONAL_RELPATH = Path("data/tclient/languages/traditional_chinese.txt")
# 审计修复（2026-11-17）：TCLocalize 调用散布在 chat/console/menus/scoreboard/spectator
# 等组件文件，原范围只扫 tclient/ 会漏掉 .62 同类事故；整目录递归扫描覆盖全部调用点。
SCAN_RELDIRS = ("src/game/client/components", "src/game/localization.cpp")

# TCLocalize("...") / TCLocalize("...", "...")，与 scripts/languages/tclient 保持同一形态
KEY_RE = re.compile(r'TCLocalize\s*\(\s*"((?:(?:\\")|[^"])*)"\s*(?:,\s*"((?:(?:\\")|[^"])*)"\s*)?\)')

BLOCK_COMMENT_RE = re.compile(r"/\*.*?\*/", re.DOTALL)
LINE_COMMENT_RE = re.compile(r"//[^\n]*")

# 宏形式的 context 参数（如 DATA_VERSION_PATH）；按源码里的字面值展开。
CONTEXT_MACROS = {"DATA_VERSION_PATH": "tclient/data_version.txt"}
CONFIG_VARIABLE_PATHS = (
    Path("src/engine/shared/config_variables.h"),
    Path("src/engine/shared/config_variables_tclient.h"),
)
CONFIG_VARIABLE_RE = re.compile(r"^MACRO_CONFIG_(INT|FLOAT|COL|STR)\(")
CONFIG_VARIABLE_HELP_CONTEXT = "ConfigVariableHelp"


def strip_comments(text):
    """去掉注释，避免把注释掉的 TCLocalize 当成真词条。

    只用最朴素的两种正则；TClient 源码里没有字符串内出现 ``//`` 或 ``/*`` 的
    TCLocalize key，因此不需要完整的 C 词法分析。
    """
    text = BLOCK_COMMENT_RE.sub("", text)
    return LINE_COMMENT_RE.sub("", text)


def collect_keys(repo):
    """收集源码里所有 TCLocalize 的 (key, context)，按出现次数计数。

    context 与 key 必须配对比较：``TCLocalize("%s not found", DATA_VERSION_PATH)``
    查的是 ``("%s not found", "data_version.txt")``，同名 key 但 context 不同不算命中。
    """
    keys = Counter()
    scanned = 0
    for rel in SCAN_RELDIRS:
        target = repo / rel
        if target.is_file():
            paths = [target]
        elif target.is_dir():
            paths = sorted(list(target.rglob("*.cpp")) + list(target.rglob("*.h")))
        else:
            continue
        for path in paths:
            try:
                text = path.read_text(encoding="utf-8")
            except UnicodeDecodeError:
                text = path.read_text(encoding="utf-8", errors="replace")
            if "TCLocalize" not in text:
                continue
            scanned += 1
            for match in KEY_RE.finditer(strip_comments(text)):
                key = match.group(1).replace('\\"', '"')
                raw_context = (match.group(2) or "").replace('\\"', '"')
                keys[(key, CONTEXT_MACROS.get(raw_context, raw_context))] += 1
    return keys, scanned


def parse_config_macro(line, path, line_number):
    match = CONFIG_VARIABLE_RE.match(line)
    if not match:
        return None

    kind = match.group(1)
    start = match.end()
    depth = 1
    in_string = False
    escaped = False
    for index in range(start, len(line)):
        char = line[index]
        if in_string:
            if escaped:
                escaped = False
            elif char == "\\":
                escaped = True
            elif char == '"':
                in_string = False
        elif char == '"':
            in_string = True
        elif char == "(":
            depth += 1
        elif char == ")":
            depth -= 1
            if depth == 0:
                arguments = line[start:index].replace("\\n", "\\\\n")
                try:
                    fields = next(csv.reader(io.StringIO(arguments), skipinitialspace=True, escapechar="\\"))
                except (csv.Error, StopIteration) as error:
                    raise RuntimeError(f"failed to parse config variable at {path}:{line_number}") from error
                expected = {"INT": 7, "FLOAT": 7, "COL": 5, "STR": 6}[kind]
                if len(fields) != expected:
                    raise RuntimeError(f"unexpected field count for config variable at {path}:{line_number}: {len(fields)}")
                return kind, fields

    raise RuntimeError(f"unterminated config variable at {path}:{line_number}")


def collect_config_help_keys(repo):
    keys = Counter()
    for relpath in CONFIG_VARIABLE_PATHS:
        path = repo / relpath
        if not path.is_file():
            continue
        for line_number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            parsed = parse_config_macro(line, relpath, line_number)
            if parsed is None:
                continue
            kind, fields = parsed
            if kind in ("INT", "FLOAT"):
                script_name, flags, help_text = fields[1], fields[5], fields[6]
            elif kind == "COL":
                script_name, flags, help_text = fields[1], fields[3], fields[4]
            else:
                script_name, flags, help_text = fields[1], fields[4], fields[5]
            if "CFGFLAG_CLIENT" not in flags.split(" | "):
                continue
            if not help_text:
                raise RuntimeError(f"client config variable {script_name} has no help text at {relpath}:{line_number}")
            keys[help_text] += 1
    return keys


def lookup_hit(entry, translated):
    """模拟 ``CLocalizationDatabase::FindString`` 的 context 回退。

    带 context 查不到时会退到默认 context 再查一次（localization.cpp:270-278）；
    反向不会回退，所以只存在于 ``[某 context]`` 段的 key 不能命中无 context 的调用。
    """
    key, context = entry
    if entry in translated:
        return True
    return bool(context) and (key, "") in translated


def collect_translated(lang_path):
    """解析词典已有的 (key, context) 对。

    词典格式：可选的 ``[context]`` 行，其后是英文行与 ``== 译文`` 行；
    空行和 ``#`` 注释行结束当前 context（与 ``twlang_tclient.decode`` 一致）。
    """
    translated = set()
    context = ""
    lines = lang_path.read_text(encoding="utf-8").splitlines()
    for index, line in enumerate(lines):
        if not line or line.startswith("#"):
            context = ""
            continue
        if line.startswith("[") and not line.startswith("[%") and line.endswith("]"):
            context = line[1:-1]
            continue
        if line.startswith("== "):
            continue
        if index + 1 < len(lines) and lines[index + 1].startswith("== "):
            translated.add((line, context))
    return translated


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", default=str(Path(__file__).resolve().parent.parent), help="repository root")
    parser.add_argument("--list", action="store_true", help="only list missing keys")
    args = parser.parse_args()

    repo = Path(args.repo).resolve()
    lang_path = repo / LANG_RELPATH
    if not lang_path.is_file():
        print(f"FAIL: language file not found: {lang_path}", file=sys.stderr)
        return 1

    keys, scanned = collect_keys(repo)
    config_help_keys = collect_config_help_keys(repo)
    for key, count in config_help_keys.items():
        keys[(key, CONFIG_VARIABLE_HELP_CONTEXT)] += count
    translated = collect_translated(lang_path)
    missing = sorted(entry for entry in keys if not lookup_hit(entry, translated))

    def label(entry):
        key, context = entry
        return f"{key}  [context: {context}]" if context else key

    if args.list:
        for entry in missing:
            print(label(entry))
        return 0 if not missing else 1

    print(f"scanned {scanned} files, {len(keys)} keys, {len(keys) - len(missing)} translated, {len(missing)} missing")
    print(f"dynamic config help: {len(config_help_keys)} unique descriptions from {sum(config_help_keys.values())} client declarations")
    if missing:
        print("missing translations in " + str(LANG_RELPATH) + ":")
        for entry in missing:
            print(f"  [{keys[entry]}x] {label(entry)}")
        print("\nAdd each key to the language file as:")
        print("  [context]            (only when the C++ call passes a context)")
        print("  <english key>")
        print("  == <chinese translation>")
        return 1
    print("OK: every TCLocalize key has a simplified Chinese translation")

    # 繁体覆盖报告（2026-11-20 审查 P2-8，非致命报警）：繁体 overlay 严重落后
    # 简体（实测缺 400+ 条），繁体玩家大量回落英文。补齐前先让门禁把缺口
    # 显性化；反向漂移（繁体有而简体无的词条）一并报警。
    trad_path = repo / TRADITIONAL_RELPATH
    if trad_path.is_file():
        trad_translated = collect_translated(trad_path)
        missing_trad = sorted(entry for entry in keys if not lookup_hit(entry, trad_translated))
        extra_trad = sorted(entry for entry in trad_translated if entry not in translated and (entry[0], "") not in translated)
        print(f"traditional coverage: {len(keys) - len(missing_trad)}/{len(keys)} keys, {len(missing_trad)} missing, {len(extra_trad)} reverse-drift")
        if missing_trad:
            print(f"WARNING (non-fatal): traditional Chinese missing {len(missing_trad)} translations in {TRADITIONAL_RELPATH}:")
            for entry in missing_trad[:20]:
                print(f"  {label(entry)}")
            if len(missing_trad) > 20:
                print(f"  ... and {len(missing_trad) - 20} more")
        if extra_trad:
            print(f"WARNING (non-fatal): {len(extra_trad)} traditional entries have no simplified counterpart:")
            for entry in extra_trad[:10]:
                print(f"  {label(entry)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
