"""Memory placement follows reachable memory observations."""
import json
import subprocess

import pytest

from .compile import _puya_sol_cmd


@pytest.mark.parametrize("observe", [False, True])
def test_memory_placement_follows_observation(tmp_path, observe):
    source = tmp_path / "Placement.sol"
    observer = "assembly { pop(mload(add(a, 32))) }" if observe else ""
    source.write_text("pragma solidity ^0.8.0; contract C { function f(bytes1 value) external pure returns(bytes1) {"
                      "bytes memory a = new bytes(2); a[1] = value;" + observer + "return a[1]; }}")
    out = tmp_path / "out"
    cmd = _puya_sol_cmd(source, [], out, None, [], None, False, None, None, [])
    subprocess.run(cmd, check=True, capture_output=True, text=True, timeout=90)
    # Inspect frontend placement before backend dead-store/constant folding.
    awst = (out / "awst.json").read_text()
    assert ("blobagg_off_" in awst) == observe


@pytest.mark.parametrize("helper", ["absent", "solidity", "yul", "reachable"])
def test_msize_tracking_is_only_emitted_when_reachable(tmp_path, helper):
    source = tmp_path / "Size.sol"
    dead = "function dead() private pure returns(uint n) { assembly { n := msize() } }" if helper == "solidity" else ""
    assembly = "function dead() -> n { n := msize() }" if helper == "yul" else ""
    assembly += "r := msize()" if helper == "reachable" else "r := mload(p)"
    source.write_text("pragma solidity ^0.8.0; contract C {" + dead
                      + "function f(uint p) external pure returns(uint r) { assembly {" + assembly + "} }}")
    out = tmp_path / "out"
    cmd = _puya_sol_cmd(source, [], out, None, [], None, False, None, None, [])
    subprocess.run(cmd, check=True, capture_output=True, text=True, timeout=90)
    awst = json.loads((out / "awst.json").read_text())

    def accesses(node):
        if isinstance(node, dict):
            if node.get("op_code") in ("load", "store") and node.get("immediates") == [1]:  # ScratchLayout::memorySizeSlot
                yield node
            for value in node.values():
                yield from accesses(value)
        elif isinstance(node, list):
            for value in node:
                yield from accesses(value)

    assert bool(list(accesses(awst))) == (helper == "reachable")
