"""A `bytes` constant whose encoding exceeds the AVM's 4,096-byte value limit, bound to a `bytes memory` variable, is
held in memory with every byte: the length and the first and last bytes read back as solc's. Expected values: solc
0.8.38 (1835d247) on py-evm, (5000, 3, 180) under legacy and via-IR. The source is written by the test, so the corpus
holds no 10 KB literal."""
from framework.dual import dual_call

DATA = bytes((i * 7 + 3) % 256 for i in range(5000))
SOURCE = f"""// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;
contract C {{
    bytes constant DATA = hex"{DATA.hex()}";
    function probe() external pure returns (uint256 length, uint8 first, uint8 last) {{
        bytes memory d = DATA;
        return (d.length, uint8(d[0]), uint8(d[4999]));
    }}
}}
"""


def test_a_constant_over_4096_bytes_bound_to_memory_keeps_its_bytes(harness, tmp_path, via_ir, profile):
    source = tmp_path / "large_constant.sol"
    source.write_text(SOURCE)
    app = harness.deploy(harness.compile(source, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile]), "C")
    values = dual_call(harness, app, profile, "probe()", (), ("uint256", "uint8", "uint8"))
    assert tuple(int(value) for value in values) == (5000, 3, 180)
