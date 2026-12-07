"""A loop in a view function reads the length of a storage array once, before the loop, because nothing can change it
while the loop runs: the AVM refuses a call back into a running application. Under --reentrant-calls a call made by
the loop can come back into the application and push or pop, so the length is read where solc reads it, at every
iteration."""
from framework.compile import awst_roots, compile_sol

SOURCE = """// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;
interface Peer { function peek(uint256) external view returns (uint256); }
contract C {
    uint256[] values;
    function total(Peer peer) external view returns (uint256 sum) {
        for (uint256 i = 0; i < values.length; ++i) sum += peer.peek(values[i]);
    }
}
"""


def test_the_length_is_read_once_without_reentrant_calls(tmp_path):
    source = tmp_path / "loop.sol"
    source.write_text(SOURCE)
    out = awst_roots(compile_sol(source, tmp_path / "plain", extra_args=["--contract-abi", "evm"]))
    assert "~loop_length_" in str(out)


def test_the_length_is_read_at_every_iteration_under_reentrant_calls(tmp_path):
    source = tmp_path / "loop.sol"
    source.write_text(SOURCE)
    out = awst_roots(compile_sol(source, tmp_path / "reentrant",
                                 extra_args=["--contract-abi", "evm", "--reentrant-calls"]))
    assert "~loop_length_" not in str(out)
