"""Storage-semantics parity matrix vs solc.

StorageParitySlots: raw sload() asserts against the words
solc's rules pin — packed byte positions from the LSB, mapping slot =
keccak(encodedKey ++ slot32) with RAW string keys and sign-extended signed
keys, dynamic data at keccak(slot) with byte-packed elements, pop() zeroing
the vacated byte, short/long string forms.

StorageParityCore: delete-struct keeps mappings, delete-array
zeroes elements, push() reference + zero default, pop-then-push reads zero.
"""
from framework.revert import Panic

SOURCE = "puyasolRegression/contracts/storage_parity_matrix.sol"

SLOT_PROBES = [
    "packedWord()", "packedWrite()", "stringKey()", "signedKey()",
    "packedArray()", "popZeroes()", "shortString()", "longString()",
    "signedArrayWord()", "shortLongRoundTrip()", "slotOffsetFacts()",
]
CORE_PROBES = [
    "deleteStructKeepsMapping()", "deleteArrayZeroesElements()",
    "pushRefAndDefault()", "popThenPushReadsZero()",
    "structStorageCopy()", "arrayStorageCopy()",
]


def _run(harness, app, sig):
    r = harness.call(app, sig, extra_fee=20_000)
    ret = r.abi_return
    ok = ret[0] if isinstance(ret, (list, tuple)) else ret
    assert ok is True, f"{sig} parity failed: {ret}"


def test_raw_word_parity(harness):
    artifacts = harness.compile(SOURCE)
    app = harness.deploy(artifacts, "StorageParitySlots")
    for sig in SLOT_PROBES:
        _run(harness, app, sig)


def test_core_semantics(harness):
    artifacts = harness.compile("puyasolRegression/contracts/storage_parity_core.sol")
    app = harness.deploy(artifacts, "StorageParityCore")
    for sig in CORE_PROBES:
        _run(harness, app, sig)


BOOLS = "puyasolRegression/contracts/storage_parity_bools.sol"


def test_bool_array_parity(harness):
    """Byte-consistent bool[] incl. the T,T discriminator and
    raw-word + pop-zeroing checks (oracle-endorsed expectations)."""
    artifacts = harness.compile(BOOLS)
    app = harness.deploy(artifacts, "BoolArrayParity")
    for sig in ("pushReadTrueTrue()", "wordAndOps()"):
        _run(harness, app, sig)


BOOL_ARRAYS = "puyasolRegression/contracts/storage_bool_arrays.sol"


def test_storage_bool_arrays(harness):
    """Bit-packed storage bool[] directly, as a struct member, as a mapping
    value and nested; expectations from legacy solc on py-evm."""
    app = harness.deploy(harness.compile(BOOL_ARRAYS), "StorageBoolArrays")

    def call(sig, *args):
        return harness.call(app, sig, *args, extra_fee=20_000).abi_return

    def out_of_bounds(sig, *args):
        return harness.call(app, sig, *args, expect_revert=Panic(0x32)).reverted

    T, F = True, False
    assert list(call("pushDirect(bool[])", [T, T])) == [3, 2]
    assert list(call("pushDirect(bool[])", [F, T, T, F, T, T, T])) == [475, 9]
    assert list(call("popDirect()")) == [219, 8]
    assert call("setDirect(uint256,bool)", 2, T) == 223
    assert out_of_bounds("readDirect(uint256)", 8)
    assert call("readDirect(uint256)", 7) is True
    assert list(call("copyDirect()")) == [T, T, T, T, T, F, T, T]

    assert list(call("pushMember(bool[])", [T, T])) == [3, 2, 7]
    assert list(call("pushMember(bool[])", [F, T, T])) == [27, 5, 7]
    assert list(call("popMember()")) == [11, 4]
    assert out_of_bounds("readMember(uint256)", 4)
    flags, tag = call("copyMember()")
    assert (list(flags), tag) == ([T, T, F, T], 7)

    assert list(call("pushKeyed(uint256,bool[])", 5, [T, T])) == [3, 2]
    assert list(call("pushKeyed(uint256,bool[])", 5, [F, T])) == [11, 4]
    assert list(call("popKeyed(uint256)", 5)) == [3, 3]
    assert out_of_bounds("readKeyed(uint256,uint256)", 5, 3)
    assert out_of_bounds("readKeyed(uint256,uint256)", 6, 0)

    assert list(call("pushNested(bool[])", [T, T])) == [3, 2, 1]
    assert list(call("pushNested(bool[])", [F, T, T, T, T, T, T, T])) == [1019, 10, 1]
    assert out_of_bounds("readNested(uint256)", 10)
    assert call("readNested(uint256)", 9) is True
