"""Every expected-failure mark of the suite says how it is held to account. A strict mark names the exception the
test fails with (`pytest.mark.xfail(..., strict=True, raises=...)`): a test that starts to pass, or fails another
way, fails the run. A non-strict mark (`strict=False`: behaviour that is purposely unsupported, where a pass is an
accident) is held by passes-under-xfail.txt, which conftest.py applies to every test under one."""

import ast

from .paths import SEMANTIC_TESTS_DIR, TESTS_DIR


def xfail_marks():
    for path in sorted(TESTS_DIR.rglob("test_*.py")):
        for node in ast.walk(ast.parse(path.read_text())):
            if isinstance(node, ast.Call) and ast.unparse(node.func) == "pytest.mark.xfail":
                yield path, node, {keyword.arg: ast.unparse(keyword.value) for keyword in node.keywords}


def test_every_strict_mark_names_its_exception_and_every_mark_says_whether_it_is_strict():
    loose = [f"{path.relative_to(TESTS_DIR)}:{node.lineno}" for path, node, keywords in xfail_marks()
             if keywords.get("strict") not in ("True", "False")
             or (keywords["strict"] == "True" and "raises" not in keywords)]
    assert not loose, f"xfail marks without strict=False, or strict=True and raises=: {loose}"


def test_the_list_of_passes_under_a_non_strict_mark_names_tests_that_exist():
    listed = [line.strip() for line in (SEMANTIC_TESTS_DIR / "passes-under-xfail.txt").read_text().splitlines()
              if line.strip() and not line.startswith("#")]
    assert listed == sorted(set(listed)), "passes-under-xfail.txt is not sorted, or lists a test twice"
    missing = []
    for entry in listed:
        file, _, name = entry.partition("::")
        source = SEMANTIC_TESTS_DIR / file
        functions = {node.name for node in ast.parse(source.read_text()).body
                     if isinstance(node, ast.FunctionDef)} if source.is_file() else set()
        if name.split("[")[0] not in functions:
            missing.append(entry)
    assert not missing, f"passes-under-xfail.txt lists tests that do not exist: {missing}"
