"""A long run of Yul `mulmod` over a modulus bound by `let` compiles and answers as solc.

Verifiers write field arithmetic this way: an inverse or square-root chain of a few hundred steps over
`let n := <prime>`. A `let` local that is never assigned again reads as its constant, so a step is one multiply and
one remainder. Read as a variable, the modulus puts a zero test and its branch at every step, and the backend does
not build a function of a few hundred such branches in a row.

Expectations are solc 0.8.39 on py-evm, legacy and via-IR, optimizer on and off (the four agree):
power(x) = x^(2^257 + 2) mod n.
"""
from pathlib import Path

import pytest
from framework.dual import awst_nodes, body_method, compile_source, invoke

FIXTURE = "puyasolRegression/contracts/yul_let_modulus_chain.sol"
N = 0x30644E72E131A029B85045B68181585D97816A916871CA8D3C208C16D87CFD47
SOLC = {  # x: power(x)
    0: 0,
    2: 17676340192597822764127959056800563553873431316908597666402260938606874038037,
    N - 1: 1,
    N + 5: 18150694930245339396394429278095571880280641381581330927718891594582683254276,
    2**256 - 1: 5053987624921549432918609122137999533654621654574078221591423554713225718852,
}


def test_a_let_modulus_leaves_no_branch_in_the_chain(tmp_path):
    """The front end alone: no step of the chain carries the zero-modulus branch."""
    source = (Path(__file__).parent / "contracts" / "yul_let_modulus_chain.sol").read_text()
    result, roots, _ = compile_source(tmp_path, source)
    assert result.returncode == 0, result.stderr
    (contract,) = [root for root in roots if root.get("_type") == "Contract"]
    body = body_method(contract["methods"], "power")
    kinds = [node.get("_type") for node in awst_nodes(body)]
    assert kinds.count("BigUIntBinaryOperation") >= 2 * 258    # a multiply and a remainder at each step
    assert "ConditionalExpression" not in kinds


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_mulmod_chain_over_a_let_modulus(harness, via_ir, profile):
    app = harness.compile_and_deploy(FIXTURE, via_yul_behavior=via_ir, ensure_budget={"power": 16_000},
                                     extra_args=["--contract-abi", profile])
    for x, expected in SOLC.items():
        assert invoke(harness, app, profile, "power(uint256)", [x]) == (expected,)
