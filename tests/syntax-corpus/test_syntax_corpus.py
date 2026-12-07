"""solc's syntax tests against the frontend (`--no-puya`): no node and no backend.

    python3 -m pytest tests/syntax-corpus -n 2                  # the check
    python3 tests/syntax-corpus/test_syntax_corpus.py --write   # record what the current compiler does

Every file under `solidity/test/libsolidity/syntaxTests` is one test, a single source or the sources of its
`==== Source: <name> ====` sections, except the files that solc only parses (`stopAfter`), that need the experimental
mode, or whose `EVMVersion` setting allows no version outside it.

- **solc accepts the file** (its expectations hold no error; warnings and infos are fine): the frontend compiles it,
  or refuses it with the first error line recorded for it in `refusals.txt`.
- **solc reports errors**: the frontend fails with the same errors, each error id as often as in the expectations,
  or does what `error-differences.txt` records for the file. Two kinds of row are expected there. An error that
  solc raises when it generates code (`UnimplementedFeatureError`, `CodeGenerationError`) or under a setting this
  run does not pass (the Yul optimizer) is not one of its analysis, which is all the frontend runs of solc: such a
  file compiles, reports its other errors, or is refused by the frontend's own check (fixed-point types). And a
  diagnostic whose whole text repeats an earlier one is printed once, so an error that solc reports twice at one
  place is counted once.

No recorded outcome may be an internal compiler error.

A file is compiled without its expectations and settings, at an EVM version its `EVMVersion` setting allows, with no
option that asks for a divergence or for delegate copies (a contract that calls itself is a recorded refusal). A
file missing from a table must do what solc does.
"""
from __future__ import annotations

import os
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
CORPUS = ROOT / "solidity" / "test" / "libsolidity" / "syntaxTests"
REFUSALS = HERE / "refusals.txt"
DIFFERENCES = HERE / "error-differences.txt"
COMPILER = Path(os.environ.get("PUYA_SOL_COMPILER") or ROOT / "build" / "puya-sol")
# An expectation line of an error: `// TypeError 3509: (55-56): <message>`.
_EXPECTED_ERROR = re.compile(r"^//\s+(\w*(?:Error|Exception)) (\d+): ", re.MULTILINE)
# The id of an error as the frontend prints it, in solc's format: `error: Error (3509): <message>`.
_PRINTED_ERROR = re.compile(r"^error: Error \((\d+)\): ", re.MULTILINE)
INTERNAL_ERROR = "Internal compiler error"
_SETTING = re.compile(r"^// (\w[\w-]*): *(.*)$", re.MULTILINE)
_SECTION = re.compile(r"^==== Source: *(.*?) *====\n", re.MULTILINE)
# solc's EVM versions in order; the compiler's default is the one a file gets unless its setting excludes it. The
# versions after the default are experimental: solc selects them only in experimental mode, and the compiler refuses
# them.
VERSIONS = ("homestead", "tangerineWhistle", "spuriousDragon", "byzantium", "constantinople", "petersburg", "istanbul",
            "berlin", "london", "paris", "shanghai", "cancun", "prague", "osaka", "amsterdam")
DEFAULT_VERSION = "osaka"


def read(path: Path) -> str:
    """The file's text; bytes that are not UTF-8 survive a write with the same error handler."""
    return path.read_text(errors="surrogateescape")


def parts(path: Path) -> tuple[str, dict[str, str]]:
    """A test file's source and its settings (the `// ====` section); the expectations are dropped."""
    body = read(path).partition("// ----")[0]
    source, _, settings = body.partition("// ====")
    return source, dict(_SETTING.findall(settings))


def sources(path: Path) -> dict[str, str]:
    """The sources of a test file by source unit name: the sections of a multi-source file, else the one source
    under the file's name."""
    source = parts(path)[0]
    pieces = _SECTION.split(source)
    if len(pieces) == 1:
        return {path.name: source}
    return dict(zip(pieces[1::2], pieces[2::2]))


def expected_errors(path: Path) -> list[tuple[str, str]]:
    """The errors of the file's expectations as (kind, id), sorted: one per expectation line."""
    return sorted(_EXPECTED_ERROR.findall(read(path).partition("// ----")[2]))


def allowed_versions(constraint: str | None) -> set[int]:
    """The indices in VERSIONS of the non-experimental versions an `EVMVersion` setting such as `>=istanbul,<paris`
    allows."""
    allowed = set(range(VERSIONS.index(DEFAULT_VERSION) + 1))
    if not constraint:
        return allowed
    for term in constraint.split(","):
        operator, name = re.fullmatch(r"\s*(>=|<=|=|>|<)?\s*(\w+)\s*", term).groups()
        at = VERSIONS.index(name)
        allowed &= {i for i in range(len(VERSIONS))
                    if {">=": i >= at, "<=": i <= at, ">": i > at, "<": i < at}.get(operator or "=", i == at)}
    return allowed


def evm_version(constraint: str | None) -> str | None:
    """The EVM version to compile at for an `EVMVersion` setting: None for the compiler's default when the setting
    allows it, else the allowed version nearest to it."""
    allowed = allowed_versions(constraint)
    default = VERSIONS.index(DEFAULT_VERSION)
    if default in allowed:
        return None
    return VERSIONS[min(allowed, key=lambda i: abs(i - default))]


def corpus() -> tuple[list[Path], list[Path]]:
    """The files of the run, sorted: those solc accepts and those whose expectations hold an error."""
    accepted, refused = [], []
    for path in sorted(CORPUS.rglob("*.sol")):
        settings = parts(path)[1]
        if "stopAfter" in settings or settings.get("experimental") == "true" \
                or not allowed_versions(settings.get("EVMVersion")):
            continue
        (refused if expected_errors(path) else accepted).append(path)
    return accepted, refused


def compile_file(path: Path) -> tuple[int, str]:
    """Run the frontend on the sources of `path`: its exit code and its output, with the folder of the run spelled
    `<dir>`."""
    version = evm_version(parts(path)[1].get("EVMVersion"))
    with tempfile.TemporaryDirectory(prefix="syntax-") as work:
        command = [str(COMPILER), "--no-puya", "--output-dir", str(Path(work) / "out"), "--log-level", "error",
                   "--no-output-logs", "--import-path", str(Path(work) / "src"),
                   *(["--evm-version", version] if version else [])]
        for name, source in sources(path).items():
            file = Path(work) / "src" / name
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_text(source, errors="surrogateescape")
            command += ["--source", str(file)]
        run = subprocess.run(command, capture_output=True, timeout=120)
    output = (run.stderr + run.stdout).decode(errors="replace")
    return run.returncode, output.replace(str(Path(work) / "src") + os.sep, "").replace(work, "<dir>")


def first_error_line(code: int, output: str) -> str:
    """The first error line of a failed run without its location; an internal compiler error anywhere in the output
    is named first."""
    first = f"exit {code} without an error line"
    for line in output.splitlines():
        if "error:" in line.lower():
            first = re.sub(r"\s+", " ", re.split("[Ee]rror:", line, maxsplit=1)[1]).strip()
            break
    return first if INTERNAL_ERROR not in output or first.startswith(INTERNAL_ERROR) else f"{INTERNAL_ERROR} after: {first}"


def first_error(path: Path) -> str | None:
    """For a file solc accepts: None when the frontend compiles it, else its first error line without the
    location."""
    code, output = compile_file(path)
    return None if code == 0 else first_error_line(code, output)


def difference(path: Path) -> str | None:
    """For a file solc reports errors in: None when the frontend fails with the same error ids, each as often, else
    what it does."""
    expected = expected_errors(path)
    code, output = compile_file(path)
    solc = "solc: " + ", ".join(f"{kind} {number}" for kind, number in expected)
    if code == 0:
        return "compiles; " + solc
    printed = sorted(_PRINTED_ERROR.findall(output))
    if INTERNAL_ERROR in output or not printed:
        return first_error_line(code, output)
    if printed == sorted(number for _, number in expected):
        return None
    return "errors " + " ".join(printed) + "; " + solc


def recorded(table: Path) -> dict[str, str]:
    rows = {}
    for line in table.read_text().splitlines() if table.is_file() else []:
        if line and not line.startswith("#"):
            name, _, outcome = line.partition("\t")
            rows[name] = outcome
    return rows


def name_of(path: Path) -> str:
    return path.relative_to(CORPUS).as_posix()


ACCEPTED, REFUSED = corpus() if CORPUS.is_dir() else ([], [])
RECORDED_REFUSALS, RECORDED_DIFFERENCES = recorded(REFUSALS), recorded(DIFFERENCES)
no_corpus = pytest.mark.skipif(not ACCEPTED, reason="the solidity checkout has no syntax tests")


@no_corpus
@pytest.mark.parametrize("path", ACCEPTED, ids=name_of)
def test_solc_accepted_source_compiles_or_is_refused_as_recorded(path):
    assert first_error(path) == RECORDED_REFUSALS.get(name_of(path))


@no_corpus
@pytest.mark.parametrize("path", REFUSED, ids=name_of)
def test_solc_refused_source_fails_with_solcs_errors_or_as_recorded(path):
    assert difference(path) == RECORDED_DIFFERENCES.get(name_of(path))


@no_corpus
def test_every_recorded_row_names_a_file_of_its_group():
    assert sorted(set(RECORDED_REFUSALS) - set(map(name_of, ACCEPTED))) == []
    assert sorted(set(RECORDED_DIFFERENCES) - set(map(name_of, REFUSED))) == []


def test_no_recorded_outcome_is_an_internal_error():
    assert [name for table in (RECORDED_REFUSALS, RECORDED_DIFFERENCES) for name, outcome in table.items()
            if INTERNAL_ERROR in outcome] == []


def write(table: Path, title: str, files: list[Path], outcome) -> int:
    with ThreadPoolExecutor(2) as pool:
        outcomes = list(pool.map(outcome, files))
    lines = [f"{name_of(path)}\t{found}" for path, found in zip(files, outcomes) if found]
    table.write_text(f"# {title}\n# regenerate: python3 tests/syntax-corpus/test_syntax_corpus.py --write\n"
                     + "\n".join(lines) + "\n")
    return len(lines)


if __name__ == "__main__":
    if sys.argv[1:] != ["--write"]:
        sys.exit(__doc__)
    refusals = write(REFUSALS, "solc's syntax tests that solc accepts and the frontend refuses: file, first error line",
                     ACCEPTED, first_error)
    differences = write(DIFFERENCES, "solc's syntax tests in which solc reports errors and the frontend does not "
                        "report the same ones: file, what the frontend does", REFUSED, difference)
    print(f"{len(ACCEPTED)} accepted files, {refusals} refused; {len(REFUSED)} files with errors, "
          f"{differences} that differ")
