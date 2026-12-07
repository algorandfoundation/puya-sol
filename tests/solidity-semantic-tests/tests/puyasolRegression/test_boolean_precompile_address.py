"""A boolean call address in Yul (Solady's 2023 ECDSA.recover: `staticcall(gas(), eq(signatureLength, 65), ...)`)
is precompile 1 (ecrecover) when true and the code-less address 0 when false (the call succeeds with no return
data). It used to take the application-call path: a compile error (puya: "unsupported type cast (from: bool, to:
bytes)"; the full-compilation bench's Masquerade). Expectations: EVM semantics, signatures from eth_keys."""

import pytest
from eth_keys import keys

from framework.dual import compile_app, invoke
from framework.revert import Check

KEY = keys.PrivateKey(bytes(range(1, 33)))
SIGNER = int(KEY.public_key.to_canonical_address().hex(), 16)


def signature(digest):
    sig = KEY.sign_msg_hash(digest)
    return sig.r.to_bytes(32, "big") + sig.s.to_bytes(32, "big") + bytes([27 + sig.v])


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_boolean_precompile_address(harness, via_ir, profile):
    artifacts = compile_app(harness, "boolean_precompile_address", via_ir, profile)
    app = harness.deploy(artifacts, "BooleanPrecompileAddress")
    for digest in (bytes(32), bytes.fromhex("11" * 32), bytes(range(32))):
        assert invoke(harness, app, profile, "recovered(bytes32,bytes)", [digest, signature(digest)],
                      ["uint256"]) == (SIGNER,)
    digest = bytes.fromhex("22" * 32)
    good = signature(digest)
    # 64 bytes: the address is 0, no return data -> InvalidSignature; v = 29: ecrecover's invalid input, the same
    invoke(harness, app, profile, "recovered(bytes32,bytes)", [digest, good[:64]], ["uint256"], reverts=Check('revert'))
    invoke(harness, app, profile, "recovered(bytes32,bytes)", [digest, good[:64] + bytes([29])], ["uint256"], reverts=Check('revert'))
    for one in (False, True):
        assert invoke(harness, app, profile, "probe(bool)", [one], ["uint256", "uint256"]) == (1, 0)
