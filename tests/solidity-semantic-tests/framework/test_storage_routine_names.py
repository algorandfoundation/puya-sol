"""The subroutines of the storage runtime are declared once, in src/builder/storage/slot/runtime/StorageRoutines.h:
the emitter makes their ids from that table and the passes over a finished program compare ids with it. A name
spelled again in a string literal elsewhere would keep working until the table's row is renamed, and then name a
subroutine nothing declares."""

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
TABLE = ROOT / "src" / "builder" / "storage" / "slot" / "runtime" / "StorageRoutines.h"
ROW = re.compile(r'^\s*X\((\w+),\s*"(\w+)",\s*(\w+),\s*(\w+),\s*(true|false)\)', re.M)


def string_literals(text):
    """(line, content) of every string literal of C++ source `text`; comments and character literals are skipped."""
    found, i, line = [], 0, 1
    while i < len(text):
        two = text[i:i + 2]
        if two == "//":
            i = text.find("\n", i)
            if i < 0:
                break
        elif two == "/*":
            end = text.index("*/", i)
            line += text.count("\n", i, end)
            i = end + 2
        elif text[i] == '"' and text[i - 1:i] == "R":
            open_ = text.index("(", i)
            close = text.index(")" + text[i + 1:open_] + '"', open_)
            found.append((line, text[open_ + 1:close]))
            line += text.count("\n", i, close)
            i = close + len(text[i + 1:open_]) + 2
        elif text[i] == "'" and text[i - 1:i].isalnum() and text[i + 1:i + 2].isalnum():
            i += 1  # a digit separator
        elif text[i] in "\"'":
            quote, start = text[i], i + 1
            i += 1
            while text[i] != quote:
                i += 2 if text[i] == "\\" else 1
            if quote == '"':
                found.append((line, text[start:i]))
            i += 1
        else:
            line += text[i] == "\n"
            i += 1
    return found


def test_the_scanner_reads_literals_and_skips_comments():
    source = ('a = "one"; // "two"\n/* "three"\n */ b = \'"\'; c = "fo\\"ur"; d = R"x(fi"ve)x";\n'
              'e = 1\'000; f = "six";\n')
    assert string_literals(source) == [(1, "one"), (3, 'fo\\"ur'), (3, 'fi"ve'), (4, "six")]


def test_storage_routine_names_are_spelled_in_the_table_alone():
    rows = ROW.findall(TABLE.read_text())
    names = [name for _, name, _, _, _ in rows]
    assert len(rows) >= 24 and len(set(names)) == len(names) == len({routine for routine, *_ in rows})
    assert {"__storage_read", "__page_write", "__far_at", "__evm_bytes_pop", "__evm_dynarr_read"} <= set(names)
    # A name without its leading underscores too (an id was once put together from such a fragment), as a whole
    # word or before a suffix: `__evm_bytes_pushed_` names something else.
    fragments = sorted((re.escape(name.lstrip("_")) for name in names), key=len, reverse=True)
    spelled = re.compile("(?<![A-Za-z0-9])(?:" + "|".join(fragments) + ")(?![A-Za-z0-9])")
    found = []
    for path in sorted((ROOT / "src").rglob("*")):
        if path.suffix not in (".h", ".cpp") or path == TABLE:
            continue
        for line, literal in string_literals(path.read_text()):
            if spelled.search(literal):
                found.append(f"{path.relative_to(ROOT)}:{line} \"{literal}\"")
    assert not found, "take the id from the table (storageRoutineId): " + ", ".join(found)
