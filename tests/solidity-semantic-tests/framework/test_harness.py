"""Focused unit tests for the semantic-test harness."""

from __future__ import annotations

from . import harness as harness_module


def test_each_compile_gets_an_isolated_output_directory(tmp_path, monkeypatch):
    source = tmp_path / "contract.sol"
    source.write_text("contract C {}\n")
    output = tmp_path / "out"
    seen_output_dirs = []

    def fake_compile_sol(_source, out_dir, **_opts):
        out_dir.mkdir(parents=True)
        (out_dir / "artifact").write_text("generated\n")
        seen_output_dirs.append(out_dir)
        return object()

    monkeypatch.setattr(harness_module, "compile_sol", fake_compile_sol)
    harness = harness_module.Harness(object(), output)

    harness.compile(source)
    harness.compile(source)

    assert seen_output_dirs == [
        output / "compile-0001",
        output / "compile-0002",
    ]

    diagnostic = output / "diagnostic.log"
    diagnostic.write_text("preserve me\n")
    harness.cleanup()

    assert diagnostic.exists()
    assert (output / "artifact").read_text() == "generated\n"
    assert all(not compile_dir.exists() for compile_dir in seen_output_dirs)


def test_a_harness_that_only_compiles_never_contacts_the_node(tmp_path, monkeypatch):
    from . import localnet as localnet_module

    def refuse(*_args, **_kwargs):
        raise AssertionError("a compile reached for the node")

    monkeypatch.setattr(localnet_module.au.ClientManager, "get_algod_client", refuse)
    monkeypatch.setattr(localnet_module.au.ClientManager, "get_kmd_client", refuse)
    net = localnet_module.LocalNet()
    source = tmp_path / "contract.sol"
    source.write_text("pragma solidity ^0.8.20;\ncontract C { function f() external pure returns (uint256) { return 1; } }\n")
    harness = harness_module.Harness(net, tmp_path / "out")

    artifacts = harness.compile(source)

    assert artifacts.by_contract["C"]["approval_teal"].exists()
    try:
        net.account
    except AssertionError as error:
        assert "reached for the node" in str(error)
    else:
        raise AssertionError("the dispenser account was read without a connection")
