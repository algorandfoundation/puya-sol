"""`delete` of storage arrays of packed elements and of structs with packed members: every word the elements held
reads zero afterwards, except, in solc's legacy pipeline, the bytes of a struct's packed word that no member owns
(set here through inline assembly). Results are solc 0.8.38's on py-evm, per code generator."""
import pytest

from framework.dual import dual_call

SOURCE = "puyasolRegression/contracts/storage_array_clears.sol"
N = 10
# Array number (0 quads, 1 entries, 2 fulls, 3 fixedEntries) to the count of raw words read from its first one.
WORDS = {0: 4, 1: 3 * N + 1, 2: 2 * N + 1, 3: 9}
# The bytes no member owns, set in entries[1] and fixedEntries[2]: the legacy pipeline's `delete` keeps them.
KEPT = {"via-ir": {}, "legacy": {(1, 5): 0xABCD00, (3, 8): 0x123400}}
# After two more elements are pushed and fixedEntries[0] and [1] are set again.
REFILLED = {
    (0, 0): 0x20000000000000001,
    (1, 0): 1, (1, 1): 0x4000000000000000300000000000000000000000000000002, (1, 2): 1,
    (1, 3): 2, (1, 4): 0x5000000000000000400000000000000000000000000000003,
    (2, 0): 0x600000000000000000000000000000005, (2, 1): 7, (2, 2): 0x700000000000000000000000000000006, (2, 3): 8,
    (3, 0): 8, (3, 1): 0xB000000000000000A00000000000000000000000000000009, (3, 2): 1,
    (3, 3): 9, (3, 4): 0xC000000000000000B0000000000000000000000000000000A, (3, 5): 1,
}


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_deleted_arrays_read_zero(harness, via_ir, profile):
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, "StorageArrayClears", fund_wei=60_000_000)
    kept = KEPT["via-ir" if via_ir else "legacy"]

    def do(signature, *arguments):
        dual_call(harness, app, profile, signature, arguments, returns=())

    def nonzero():
        words = {(which, i): dual_call(harness, app, profile, "raw(uint256,uint256)", (which, i))[0]
                 for which, count in WORDS.items() for i in range(count)}
        return {at: word for at, word in words.items() if word}

    do("fill(uint256)", N)
    do("dirty(uint256,uint256,uint256)", 1, 1, 0xABCD)
    do("dirty(uint256,uint256,uint256)", 3, 2, 0x1234)
    assert dual_call(harness, app, profile, "lengths()", returns=("uint256",) * 3) == (N, N, N)
    for clear in ("clearQuads()", "clearEntries()", "clearFixed()", "clearFulls()"):
        do(clear)
    assert dual_call(harness, app, profile, "lengths()", returns=("uint256",) * 3) == (0, 0, 0)
    assert nonzero() == kept
    assert dual_call(harness, app, profile, "guards()") == (2**256 - 1,)
    # What is pushed afterwards starts from the cleared words.
    do("fill(uint256)", 2)
    assert nonzero() == {**REFILLED, **kept}
    assert dual_call(harness, app, profile, "entries(uint256)", (1,),
                     returns=("uint256", "uint128", "uint64", "uint64", "bool")) == (2, 3, 4, 5, False)
    assert dual_call(harness, app, profile, "fixedEntries(uint256)", (2,),
                     returns=("uint256", "uint128", "uint64", "uint64", "bool")) == (0, 0, 0, 0, False)
    assert dual_call(harness, app, profile, "fulls(uint256)", (1,), returns=("uint128", "uint128", "uint256")) == (6, 7, 8)
