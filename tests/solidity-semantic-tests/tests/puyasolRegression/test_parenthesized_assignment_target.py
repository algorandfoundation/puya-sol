"""A parenthesized write target (`(v.c) = x`, `(v.a)++`, `delete (v.c)`, `((local)) += 1`): SolcFacts::referenceSources
skipped value-typed tuple components, parentheses included, so a parenthesized memory member had no root and the write
stored into the target lowered as a read (puya: "deserialization failed: 'SubroutineCallExpression'"; the
full-compilation bench's CP and its reflection-token family). Expectation: what the unparenthesized write does."""

from framework.dual import dual_call


def test_parenthesized_assignment_target(harness, via_ir, profile):
    artifacts = harness.compile("puyasolRegression/contracts/parenthesized_assignment_target.sol",
                                via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, "ParenthesizedTarget", fund_wei=20_000_000)
    check = lambda sig, args, ret: dual_call(harness, app, profile, sig, args, ret)
    for x in (0, 4, 1000):
        assert check("memberTargets(uint256)", [x], ["uint256", "uint256", "uint256"]) == (x, x + 1, 3 * x)
        assert check("unaryTargets(uint256)", [x], ["uint256", "uint256", "uint256"]) == (x + 11, x + 1, 0)
    assert check("otherTargets(uint256)", [4], ["uint256", "uint256", "uint256"]) == (9, 10, 0)
    assert check("stored()", [], ["uint256"]) == (10,)
