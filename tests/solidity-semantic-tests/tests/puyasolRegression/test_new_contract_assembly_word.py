"""A contract-typed local read by inline assembly and set from `new C()` (declared, or assigned later): the assembly
word copy converted the created application as if it were already an account (puya: "ARC4Decode.value: expression
of WType application received"; the full-compilation bench's GroupWalletFactory). Expectation: the word equals
`uint256(uint160(address(c)))`, a fresh contract each call."""

import pytest

from framework.dual import compile_app, invoke


# The EVM ABI only: the expectation compares with Solidity's 160-bit `address(c)`, which the ARC-4 profile's 32-byte
# Algorand addresses do not have (`uint160(address)` is a compile error there).
@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["evm"])
def test_new_contract_assembly_word(harness, via_ir, profile):
    artifacts = compile_app(harness, "evm/new_contract_assembly_word", via_ir, profile)
    factory = harness.deploy(artifacts, "Factory", fund_wei=20_000_000)
    master = (7).to_bytes(32, "big")
    seen = set()
    for name in ("declared(address)", "assigned(address)", "declared(address)"):
        word, solidity = invoke(harness, factory, profile, name, [master], ["uint256", "uint256"])
        assert word == solidity != 0, (name, word, solidity)
        seen.add(word)
    assert len(seen) == 3  # each call created a new contract
