"""An array that arrives as one value assigned to storage: whole-word elements go to storage as runs of words, the
old tail is cleared, and what lies around the array is untouched. Results are solc 0.8.38's on py-evm, the same
under both of its code generators."""
import pytest
from algosdk.encoding import encode_address

from framework.dual import dual_call
from framework.revert import Panic

SOURCE = "puyasolRegression/contracts/array_value_store.sol"
M = 2**256
KEY = 7
SIGNED = [-1, 2**255 - 1, -2**255, 0, -(2**200) - 5]


def w(n, seed):
    return [pow(seed * 1000 + i + 2, 7, M - 189) for i in range(n)]


def b32(values):
    return [value.to_bytes(32, "big") for value in values]


# (calls, digest, lengths, raw words of `words` past and before its end)
STEPS = (
    ((("storeWords(uint256[])", (w(100, 1),)), ("storeHashes(bytes32[])", (b32(w(70, 2)),)),
      ("storeSigned(int256[])", (SIGNED,)),
      ("storePairs(uint256[2][])", ([[a, b] for a, b in zip(w(40, 3), w(40, 4))],)),
      ("storeQuads(uint64[])", ([x % 2**64 for x in w(9, 5)],)), ("storeKeyed(uint256,uint256[])", (KEY, w(64, 6))),
      ("storeFixed(uint256[16],bytes32[6])", (w(16, 7), b32(w(6, 8))))),
     "eb900d4813add413f5f8c597c48eb1ced5a5c12a82ab3d6da79601f033d53470", (100, 70, 5, 40, 9, 64),
     {99: 1961151899000110417701, 100: 0}),
    # Every destination shrinks: the words past the new length read zero.
    ((("storeWords(uint256[])", (w(3, 9),)), ("storeHashes(bytes32[])", (b32(w(1, 10)),)),
      ("storeSigned(int256[])", ([],)), ("storePairs(uint256[2][])", ([[5, 6]],)),
      ("storeKeyed(uint256,uint256[])", (KEY, w(2, 11)))),
     "7d0bc3349a2f1f5c539f310d815d2fb2e0828974292667fb324dd033b5ab5625", (3, 1, 0, 1, 9, 2),
     {2: 4797869203167173582082064384, 3: 0, 63: 0, 64: 0, 99: 0}),
    # 65 words: more than one storage page whatever the array's first word is.
    ((("storeWords(uint256[])", (w(65, 12),)),),
     "b3665eb14bf2c10c8d6d35bf8935db9380a341e4028476b345bc134d59e23f6b", (65, 1, 0, 1, 9, 2),
     {64: 37234304568514995376786045056, 65: 0}),
    ((("storeWords(uint256[])", ([],)),),
     "bd8d5b1be899384083e267472facc4727680e7a74aa33a7c03a576943a6b2616", (0, 1, 0, 1, 9, 2), {0: 0}),
)


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_array_values_are_stored_as_solc_stores_them(harness, via_ir, profile):
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, "ArrayValueStore", fund_wei=60_000_000)
    for calls, digest, lengths, raw in STEPS:
        for signature, arguments in calls:
            dual_call(harness, app, profile, signature, arguments, returns=(), signed=True)
        assert dual_call(harness, app, profile, "digest(uint256)", (KEY,), returns=("bytes32",)) == (bytes.fromhex(digest),)
        assert dual_call(harness, app, profile, "lengths(uint256)", (KEY,), returns=("uint256",) * 6) == lengths
        assert {i: dual_call(harness, app, profile, "rawWord(uint256)", (i,))[0] for i in raw} == raw


def accounts(profile):
    """Seven accounts: 20-byte EVM addresses, or 32-byte Algorand accounts that use every byte of their word."""
    if profile == "evm":
        return ["0x" + f"{n:040d}" for n in (11, 22, 33, 44, 55, 66, 77)]
    return [encode_address((M - n * 2**200 - n).to_bytes(32, "big")) for n in (11, 22, 33, 44, 55, 66, 77)]


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_address_arrays_are_stored_whole(harness, via_ir, profile):
    """An address element has a storage word to itself: the accounts read back as given, in a dynamic array and in
    a fixed one, and a shorter dynamic array leaves nothing of the longer one."""
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, "ArrayValueStore", fund_wei=20_000_000)
    given = accounts(profile)

    def read(name, i):
        if profile == "evm":
            return dual_call(harness, app, profile, f"{name}(uint256)", (i,), returns=("address",))[0]
        return harness.call(app, f"{name}(uint256)", i).abi_return

    for holders, owners in ((given, given[:5]), (given[5:], given[2:])):
        dual_call(harness, app, profile, "storeAccounts(address[],address[5])", (holders, owners), returns=())
        assert [read("holders", i) for i in range(len(holders))] == holders
        assert [read("owners", i) for i in range(5)] == owners
        dual_call(harness, app, profile, "holders(uint256)", (len(holders),), returns=("address",), reverts=Panic(0x32))
