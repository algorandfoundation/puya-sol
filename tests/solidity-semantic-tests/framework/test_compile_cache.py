"""Focused unit tests for the semantic harness's compiler cache."""

from __future__ import annotations

import subprocess
import sys

import pytest

from . import compile as compile_module


def test_frontend_command_uses_explicit_no_puya(tmp_path):
    source = tmp_path / "C.sol"
    cmd = compile_module._puya_sol_cmd(
        source,
        [source],
        tmp_path / "out",
        None,
        [],
        None,
        False,
        None,
        None,
    )

    assert "--no-puya" in cmd
    assert "--puya-path" not in cmd


def _fake_backend(root):
    """A `puya` entry point whose interpreter imports packages from `root`."""
    for name in ("puya", "_puya_lib"):
        (root / "site" / name).mkdir(parents=True)
        (root / "site" / name / "__init__.py").write_text("")
    python = root / "python"
    python.write_text(f'#!/bin/sh\nPYTHONPATH="{root / "site"}" exec "{sys.executable}" "$@"\n')
    puya = root / "puya"
    puya.write_text(f"#!{python}\nprint('puya 0.0')\n")
    python.chmod(0o755)
    puya.chmod(0o755)
    return puya


def _backend_sig(puya):
    compile_module._backend_identity.cache_clear()
    return compile_module._backend_identity(puya)


def test_backend_signature_tracks_untracked_directories(tmp_path):
    puya = _fake_backend(tmp_path)
    clean = _backend_sig(puya)
    extra = tmp_path / "site" / "puya" / "extras"
    extra.mkdir()
    (extra / "pass.py").write_text("VALUE = 1\n")
    added = _backend_sig(puya)
    (extra / "pass.py").write_text("VALUE = 2\n")
    edited = _backend_sig(puya)
    (extra / "pass.py").rename(extra / "renamed.py")
    renamed = _backend_sig(puya)
    assert clean and len({clean, added, edited, renamed}) == 4
    assert _backend_sig(puya) == renamed


# ── import-tree ownership and import-closure keys (compiles for real) ──────

_MAIN = ('pragma solidity >=0.8.0; import "./Lib.sol"; contract Main '
         '{ function f() external pure returns (uint64) { return L.x(); } }')


def _lib(value: int) -> str:
    return ('pragma solidity >=0.8.0; library L '
            f'{{ function x() internal pure returns (uint64) {{ return {value}; }} }}')


@pytest.fixture
def private_cache(tmp_path, monkeypatch):
    from . import puya_serve
    cache = tmp_path / "cache"
    monkeypatch.setattr(compile_module, "CACHE_DIR", cache)
    monkeypatch.setattr(compile_module, "_BACKEND_CACHE_DIR", cache / "backend")
    monkeypatch.setattr(puya_serve, "_DISABLED", True)
    if not compile_module.COMPILER.exists():
        pytest.skip("puya-sol binary not built")
    return cache


def _borrowed_tree(tmp_path, main: str):
    tree = tmp_path / "borrowed"
    tree.mkdir()
    (tree / "Main.sol").write_text(main)
    (tree / "Lib.sol").write_text(_lib(1))
    (tree / "sentinel.txt").write_text("caller-owned")
    return tree


def _compile_tree(tree, out):
    return compile_module.compile_sol(tree / "Main.sol", out, extra_sources=[tree / "Main.sol"],
                                      extra_import_dir=tree)


def test_caller_import_dir_survives_compile_error(tmp_path, private_cache):
    tree = _borrowed_tree(tmp_path, "deliberately invalid Solidity")
    with pytest.raises(compile_module.CompileError):
        _compile_tree(tree, tmp_path / "out")
    assert (tree / "sentinel.txt").read_text() == "caller-owned"


def test_caller_import_dir_survives_success_and_cache_hit(tmp_path, private_cache, monkeypatch):
    tree = _borrowed_tree(tmp_path, _MAIN)
    assert "Main" in _compile_tree(tree, tmp_path / "out1").by_contract
    assert (tree / "sentinel.txt").exists()

    run = subprocess.run

    def no_compile(cmd, *args, **kwargs):
        assert cmd[0] != str(compile_module.COMPILER), "expected an L1 cache hit"
        return run(cmd, *args, **kwargs)

    monkeypatch.setattr(compile_module.subprocess, "run", no_compile)
    assert "Main" in _compile_tree(tree, tmp_path / "out2").by_contract
    assert (tree / "sentinel.txt").exists() and (tree / "Lib.sol").exists()


def test_the_awst_is_given_on_request_and_kept_out_of_the_cache(tmp_path, private_cache):
    """The AWST is most of a compile's bytes and few tests read it. A cache entry holds none; awst_roots reads the
    one the compile's own frontend run left in its output, and after a cache hit, whose output has none, has the
    frontend make the same roots again."""
    tree = _borrowed_tree(tmp_path, _MAIN)
    fresh = _compile_tree(tree, tmp_path / "out1")
    assert (tmp_path / "out1" / "awst.json").is_file()
    roots = compile_module.awst_roots(fresh)
    assert roots and not list((private_cache / "l1").rglob("awst.json"))
    hit = _compile_tree(tree, tmp_path / "out2")
    assert "Main" in hit.by_contract and not (tmp_path / "out2" / "awst.json").exists()
    assert compile_module.awst_roots(hit) == roots


def test_a_split_fixture_keeps_its_folder(tmp_path, monkeypatch):
    """The sources of a multi-source fixture are written to a folder named after their content: the same fixture
    gives the same paths on every split (the compiler writes source paths into the AWST, which keys the backend
    cache), another content another folder."""
    from multisource_splitter import split_multisource
    monkeypatch.setattr("tempfile.tempdir", str(tmp_path))
    fixture = tmp_path / "multi.sol"
    fixture.write_text('==== Source: a.sol ====\ncontract A {}\n==== Source: b.sol ====\nimport "a.sol";\n'
                       'contract B is A {}\n// ----\n')
    first, second = split_multisource(fixture), split_multisource(fixture)
    assert first == second and first[0].name == "b.sol" and first[0].is_file()
    assert first[2].name == "root" and first[2].parent.parent == tmp_path / "puyasol-multisource"
    # A source named above the import directory stays inside the fixture's own folder.
    above = tmp_path / "above.sol"
    above.write_text('==== Source: ../x.sol ====\ncontract X {}\n==== Source: y.sol ====\nimport "../x.sol";\n'
                     'contract Y is X {}\n// ----\n')
    main, sources, root, _ = split_multisource(above)
    assert root.parent.parent == tmp_path / "puyasol-multisource" and (root.parent / "x.sol").is_file()
    assert all(source.is_file() for source in sources) and main.name == "y.sol"
    fixture.write_text(fixture.read_text().replace("contract A {}", "contract A { uint256 x; }"))
    assert split_multisource(fixture)[2] != first[2]


def test_stale_entries_are_evicted(private_cache):
    """Entries of other compiler builds and the flat entries of the earlier layout are deleted; this build's
    entries, the AWST-keyed backend cache and the logs stay."""
    current = compile_module._l1_dir()
    for path in (current / ("a" * 64), private_cache / "l1" / "0123456789abcdef" / ("b" * 64),
                 private_cache / ("c" * 64), private_cache / "backend" / ("d" * 64)):
        path.mkdir(parents=True)
        (path / "C.arc56.json").write_text("{}")
    (private_cache / "puya_serve.stats.jsonl").write_text("")
    assert compile_module.evict_stale_entries() == 2
    assert sorted(p.name for p in private_cache.iterdir()) == ["backend", "l1", "puya_serve.stats.jsonl"]
    assert [p.name for p in (private_cache / "l1").iterdir()] == [current.name]
    assert (current / ("a" * 64) / "C.arc56.json").exists()
    assert (private_cache / "backend" / ("d" * 64) / "C.arc56.json").exists()
    assert compile_module.evict_stale_entries() == 0


@pytest.mark.parametrize("directive", [
    'import "./Lib.sol";', 'import{L}from"./Lib.sol";', 'import /* c */ "./Lib.sol";',
    'import // c\n  "./Lib.sol";'])
def test_edited_import_misses_the_cache(tmp_path, private_cache, directive):
    tree = tmp_path / "imports"
    tree.mkdir()
    (tree / "Main.sol").write_text(_MAIN.replace('import "./Lib.sol";', directive))
    teal = []
    for i, value in enumerate((1, 2)):
        (tree / "Lib.sol").write_text(_lib(value))
        artifacts = compile_module.compile_sol(tree / "Main.sol", tmp_path / f"out{i}",
                                               extra_args=["--import-path", str(tree)])
        teal.append(artifacts.by_contract["Main"]["approval_teal"].read_text())
    assert teal[0] != teal[1]


def test_import_closure_follows_roots_and_remappings(tmp_path):
    (tmp_path / "src").mkdir()
    (tmp_path / "lib/dep").mkdir(parents=True)
    (tmp_path / "src/Main.sol").write_text('import {A} from "./A.sol";\nimport "@dep/B.sol";')
    (tmp_path / "src/A.sol").write_text('import * as C from "C.sol";')
    (tmp_path / "lib/dep/B.sol").write_text("")
    (tmp_path / "lib/C.sol").write_text('import "libs/AVM.sol";')
    closure = compile_module._import_closure(
        [tmp_path / "src/Main.sol"], None, [f"@dep/={tmp_path}/lib/dep/"],
        ["--import-path", str(tmp_path / "lib")])
    assert closure == sorted(p.resolve() for p in (
        tmp_path / "src/A.sol", tmp_path / "lib/dep/B.sol", tmp_path / "lib/C.sol"))


def test_import_scan_reads_solidity_lexing():
    lex = compile_module._lex_imports
    assert lex('import{A}from"a.sol";import*as B from \'b.sol\';import "c.sol" as C;') == [
        "a.sol", "b.sol", "c.sol"]
    assert lex('import /* "x.sol" */ "d.sol"; // import "y.sol";\n/* import "z.sol"; */') == ["d.sol"]
    assert lex('string constant s = "import \\"w.sol\\";"; import "\\x2e/e.sol";') == ["./e.sol"]
    assert lex("contract importer { uint important; }") == []


def test_unreadable_import_disables_the_l1_cache(tmp_path):
    main = tmp_path / "Main.sol"
    main.write_text("import ;")
    with pytest.raises(compile_module.UnparsedImport):
        compile_module._lex_imports(main.read_text())
    assert compile_module._compute_cache_key(main, [main], None, [], None, None, None) is None


def test_unidentified_backend_disables_caching(tmp_path, monkeypatch):
    monkeypatch.setattr(compile_module, "PUYA", tmp_path / "no-puya")
    compile_module._backend_identity.cache_clear()
    assert compile_module._puya_backend_sig() == ""
    assert not compile_module._caching_enabled()
    compile_module._backend_identity.cache_clear()
