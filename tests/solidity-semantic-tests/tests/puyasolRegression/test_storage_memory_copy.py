"""Storage arrays and bytes/string copied to memory beyond one 4 KB AVM value.

The copy streams storage pages into the arena (StorageMemoryCopy); it used to
read the whole array into one value (`pushint 127; <=; assert`). Expectations
measured on solc 0.8.34 + py-evm, legacy and via-IR agree. Fills run in the
same chunks as on the EVM (the loop index restarts per call).
"""
import pytest
from algosdk import encoding

from framework import as_int
from framework.dual import dual_call
from framework.revert import Check

CONTRACT = "puyasolRegression/contracts/storage_memory_copy.sol"
PROFILES = pytest.mark.parametrize("profile", ["arc4", "evm"])
PROMOTION = pytest.mark.parametrize("promotion", [True, False], ids=["promoted", "no-promotion"])


def norm(kind, value):
    if kind == "address":
        if isinstance(value, int):  # ARC4: dual_call's as_int of the 32-byte account
            return value
        raw = encoding.decode_address(value) if isinstance(value, str) and len(value) == 58 else value
        return int(raw, 16) if isinstance(raw, str) else int.from_bytes(bytes(raw), "big")
    if kind.startswith("bytes"):
        return bytes(value).hex()
    value = as_int(value) if not isinstance(value, int) else value
    if kind.startswith("int"):
        bits = int(kind[3:])
        value = value - (1 << 256) if value >= 1 << 255 else value - (1 << bits) if value >= 1 << (bits - 1) else value
    return value


def invoke(harness, app, profile, signature, returns=("uint256",), arguments=()):
    values = dual_call(harness, app, profile, signature, arguments, returns, budget_pool=16)
    return tuple(norm(kind, value) for kind, value in zip(returns, values, strict=True))


def deploy(harness, profile, promotion, contract="StorageCopy", slots=None):
    args = ["--contract-abi", profile]
    if not promotion:
        args.append("--no-memory-promotion")
    if slots:
        args += ["--evm-memory-slots", str(slots)]
    return harness.deploy(harness.compile(CONTRACT, extra_args=args), contract, extra_funding_microalgos=300_000_000)


def fill(harness, app, profile, n):
    send = lambda sig, *a: invoke(harness, app, profile, sig, (), a)
    for k in range(0, n, 40):
        send("fill(uint256)", min(40, n - k))
    for k in range(0, n, 200):
        send("fillStructs(uint256)", min(200, n - k))
    for _ in range(3):
        send("fillNested(uint256,uint256)", 1, n // 3 + 1)
    send("fillFixed()")


A = 0x1000
# EVM (legacy == via-IR), per n.
EXPECTED = {
    128: {"copySum": (7232, 128, 22), "copyAssign": (7232, 128), "copyArgument": (7232,), "copyViaReturn": (7232,),
          "copyIsIndependent": (1, 4), "copySmall": (2368, 128), "copyStructs": (13000, 128), "copyNested": (131709, 3),
          "copyFixed": (46350, 304), "copyAddrs": (526656, 128, A + 7), "copyFlags": (45, 128),
          "copySigned": (-36032, 128, -293), "copyTags": (0, 128, "07070707")},
    200: {"copySum": (11900, 200, 118), "copyAssign": (11900, 200), "copyArgument": (11900,), "copyViaReturn": (11900,),
          "copyIsIndependent": (1, 4), "copySmall": (3900, 200), "copyStructs": (31200, 200), "copyNested": (207633, 3),
          "copyFixed": (46350, 304), "copyAddrs": (823100, 200, A + 39), "copyFlags": (70, 200),
          "copySigned": (-56100, 200, -261), "copyTags": (0, 200, "27272727")},
    1000: {"copySum": (59500, 1000, 118), "copyAssign": (59500, 1000), "copyArgument": (59500,), "copyViaReturn": (59500,),
           "copyIsIndependent": (1, 4), "copySmall": (19500, 1000), "copyStructs": (156000, 1000),
           "copyNested": (1168833, 3), "copyFixed": (46350, 304), "copyAddrs": (4115500, 1000, A + 39),
           "copyFlags": (350, 1000), "copySigned": (-280500, 1000, -261), "copyTags": (7168, 1000, "27272727")},
}
RETURNS = {"copySum": ("uint256",) * 3, "copyAssign": ("uint256",) * 2, "copyArgument": ("uint256",),
           "copyViaReturn": ("uint256",), "copyIsIndependent": ("uint256",) * 2, "copySmall": ("uint256",) * 2,
           "copyStructs": ("uint256",) * 2, "copyNested": ("uint256",) * 2, "copyFixed": ("uint256",) * 2,
           "copyAddrs": ("uint256", "uint256", "address"), "copyFlags": ("uint256",) * 2,
           "copySigned": ("int256", "uint256", "int16"), "copyTags": ("uint256", "uint256", "bytes4")}


def check_copies(harness, app, profile, n, skip=()):
    got = {name: invoke(harness, app, profile, name + "()", RETURNS[name]) for name in EXPECTED[n] if name not in skip}
    assert got == {name: value for name, value in EXPECTED[n].items() if name not in skip}


@PROFILES
@PROMOTION
@pytest.mark.parametrize("n", [128, 200])
def test_storage_array_copy_over_value_capacity(harness, profile, promotion, n):
    """uint256[], uint8[], bool[], int16[], bytes4[], address[], a struct array,
    uint256[][] and a static uint256[300] copied to memory locals, assignments,
    arguments and internal returns."""
    app = deploy(harness, profile, promotion)
    fill(harness, app, profile, n)
    check_copies(harness, app, profile, n)


@PROFILES
@PROMOTION
def test_storage_bytes_copy_over_value_capacity(harness, profile, promotion):
    """bytes and string copied to memory: empty, short form, the 31/32 border, long, over 4 KB."""
    expected = {0: ((0, 0, "00"), (0, 0)), 10: ((1, 10, "40"), (65, 10)), 31: ((276, 31, "d3"), (619, 31)),
                32: ((276, 32, "da"), (619, 32)), 100: ((764, 100, "b6"), (2729, 100)),
                5000: ((48833, 5000, "b2"), (140712, 5000))}
    app = deploy(harness, profile, promotion)
    length = 0
    for m, (blob, text) in expected.items():
        while length < m:
            step = min(200, m - length)
            invoke(harness, app, profile, "fillBytes(uint256)", (), (step,))
            length += step
        assert invoke(harness, app, profile, "copyBlob()", ("uint256", "uint256", "bytes1")) == blob
        assert invoke(harness, app, profile, "copyText()", ("uint256", "uint256")) == text


@PROFILES
def test_storage_static_row_copy(harness, profile):
    """A static uint256[256] (8 KB) storage row copied to a memory local; returning
    it whole exceeds one value and the return log, so it reverts."""
    app = deploy(harness, profile, True, "StorageRow")
    assert invoke(harness, app, profile, "rowSum()", ("uint256", "uint256")) == (0, 0)
    invoke(harness, app, profile, "fillRow()", ())
    assert invoke(harness, app, profile, "rowSum()", ("uint256", "uint256")) == (65536, 511)
    if profile == "arc4":
        assert harness.call(app, "rowReturn()", extra_fee=40_000, expect_revert=Check('EVM memory array value exceeds AVM stack limit')).reverted


@pytest.mark.needs_promotion("1,000 elements copied into memory by reference exceed the opcode budget the call is given")
def test_storage_array_copy_1000(harness):
    """1000 elements: the copies need 32 scratch pages of memory (struct copies
    allocate each element). copySigned's and copyTags' own summing loops (not
    their copies) exceed the pooled opcode budget; copyOnly copies alone."""
    app = deploy(harness, "arc4", True, slots=32)
    fill(harness, app, "arc4", 1000)
    check_copies(harness, app, "arc4", 1000, skip=("copySigned", "copyTags"))
    lengths = [invoke(harness, app, "arc4", "copyOnly(uint256)", ("uint256",), (which,))[0] for which in range(8)]
    assert lengths == [1000, 1000, 1000, 1000, 1000, 3, 1000, 0]


def test_storage_small_direct_return(harness):
    """`return small;` from an external function reads storage straight into the ABI value."""
    app = deploy(harness, "arc4", True)
    fill(harness, app, "arc4", 10)
    assert tuple(harness.call(app, "getSmall()").abi_return) == tuple(range(10))


@PROFILES
@PROMOTION
def test_storage_copy_per_word_storage(harness, profile, promotion):
    """Per-word storage boxes (assembly reads a computed slot): the copies read
    through the generic span reader, word by word off the dense pages. Box
    references (one per word) bound these copies far below one value."""
    app = deploy(harness, profile, promotion, "PerWordCopy")
    expected = [[(1760, 10), (990, 10), (3960, 10), (2475, 10)], [(5970, 20), (3330, 20), (13320, 20), (8400, 20)],
                [(12630, 30), (7020, 30), (28080, 30), (17775, 30)], [(21740, 40), (12060, 40), (48240, 40), (30600, 40)]]
    for want in expected:
        invoke(harness, app, profile, "fill(uint256)", (), (10,))
        got = [invoke(harness, app, profile, f + "()", ("uint256",) * 2)
               for f in ("copyArr", "copySmall", "copyStructs", "copyBlob")]
        assert got == want


@PROFILES
def test_storage_struct_copy_across_pages(harness, profile):
    """A 3-word struct of scalars (uint128, int64 and bytes4 packed in its
    middle word): structs straddle 64-word storage pages. 150 structs take
    24 KB of memory: 16 scratch pages."""
    app = deploy(harness, profile, True, slots=16)
    expected = [(6845124239, -408, 50), (13975483505, -833, 100), (20552210425, -1225, 150)]
    for want in expected:
        invoke(harness, app, profile, "fillQ(uint256)", (), (50,))
        assert invoke(harness, app, profile, "copyQ()", ("uint256", "int256", "uint256")) == want
