"""EVM profile: `calldata` parameters are validated lazily, as solc does.

solc checks a calldata parameter's offset and length at entry, an element or a nested tail
when it is accessed, and every reachable value when the whole value is used (copy,
abi.encode, this.f(x), emit, storage). Data never read is never checked. Expectations:
solc 0.8.35 via-IR on py-evm (legacy codegen agrees except `boCopy/dirty1`, where solc's
legacy calldata->memory copy of a value array does not validate: not followed). solc's
Panic(0x32) for an index out of range is an empty revert here (user policy).
"""
from eth_abi import encode
from framework.values import evm_selector

SOURCE = "puyasolRegression/contracts/evm/lazy_calldata.sol"
PREFIX = bytes.fromhex("151f7c75")
M = 1 << 256
U = "uint256"
BO = "bool[]"
D_T = "(bool,uint8,bytes)"


def W(v):
    return (v % M).to_bytes(32, "big")


def patch(body, pairs):
    b = bytearray(body)
    for i, v in pairs:
        b[32 * i:32 * i + 32] = W(v)
    return bytes(b)


def cases():
    out = []
    def add(name, fn, sig_args, types, values, pairs=()):
        out.append((name, f"{fn}({','.join(sig_args)})", patch(encode(types, values), pairs)))
    bo = [True, False, True]
    # bool[] x at word 0 (offset); extra uint args after it; tail: len then elements.
    for tag, pairs in (("ok", ()), ("dirty1", "dirty1")):
        def P(extra):  # element 1 of x sits at word 1 + extra + 2
            return () if pairs == () else ((1 + extra + 2, 2),)
        add(f"boNever/{tag}", "boNever", [BO], [BO], [bo], P(0))
        add(f"boLen/{tag}", "boLen", [BO], [BO], [bo], P(0))
        for i in (0, 1, 5):
            add(f"boAt({i})/{tag}", "boAt", [BO, U], [BO, U], [bo, i], P(1))
        for a, b in ((0, 1), (0, 3), (2, 1)):
            add(f"boSlice({a}:{b})/{tag}", "boSlice", [BO, U, U], [BO, U, U], [bo, a, b], P(2))
        for a, b in ((0, 1), (1, 3)):
            add(f"boSliceAt({a}:{b})/{tag}", "boSliceAt", [BO, U, U, U], [BO, U, U, U], [bo, a, b, 0], P(3))
        for fn in ("boCopy", "boEnc", "boExt", "boEmit", "boStore"):
            add(f"{fn}/{tag}", fn, [BO], [BO], [bo], P(0))
        for i in (0, 1):
            add(f"boInt({i})/{tag}", "boInt", [BO, U], [BO, U], [bo, i], P(1))
            add(f"boExtInt({i})/{tag}", "boExtInt", [BO, U], [BO, U], [bo, i], P(1))
    # entry checks: offset / length out of range revert whatever the function reads
    add("boNever/off_2^64", "boNever", [BO], [BO], [bo], ((0, 1 << 64),))
    add("boNever/len_past", "boNever", [BO], [BO], [bo], ((1, 4),))
    add("boNever/len_2^64", "boNever", [BO], [BO], [bo], ((1, 1 << 64),))
    for i in (0, 1):
        add(f"u8At({i})/hi1", "u8At", ["uint8[]", U], ["uint8[]", U], [[1, 2, 3], i], ((4, 256),))
        add(f"eAt({i})/e3", "eAt", ["uint8[]", U], ["uint8[]", U], [[0, 1, 2], i], ((4, 3),))
        add(f"addrAt({i})/top1", "addrAt", ["address[]", U], ["address[]", U],
            [["0x" + "11" * 20, "0x" + "22" * 20], i], ((4, (1 << 255) | 0x22),))
    # uint256[][] [[1,2],[3]]: words 0 off, 1 i, 2 len=2, 3 off0, 4 off1, ...
    nn = [[1, 2], [3]]
    for i in (0, 1):
        add(f"nInLen({i})/off1_2^64", "nInLen", ["uint256[][]", U], ["uint256[][]", U], [nn, i], ((4, 1 << 64),))
    add("nAt(0,1)/off1_past", "nAt", ["uint256[][]", U, U], ["uint256[][]", U, U], [nn, 0, 1], ((5, 0x1000),))
    add("nAt(1,0)/off1_past", "nAt", ["uint256[][]", U, U], ["uint256[][]", U, U], [nn, 1, 0], ((5, 0x1000),))
    # D (bool, E, bytes) dynamic struct: word 0 off; tail at word 1: b, e, off d
    d = (True, 1, b"hi")
    for fn in ("dB", "dE", "dDLen"):
        add(f"{fn}/ok", fn, [D_T], [D_T], [d])
        add(f"{fn}/b2", fn, [D_T], [D_T], [d], ((1, 2),))
        add(f"{fn}/e3", fn, [D_T], [D_T], [d], ((2, 3),))
        add(f"{fn}/offd_2^64", fn, [D_T], [D_T], [d], ((3, 1 << 64),))
    # uint8[3] calldata inline in the head; the head must fit even when nothing is read
    for i in (0, 1):
        add(f"s3At({i})/hi1", "s3At", ["uint8[3]", U], ["uint8[3]", U], [[1, 2, 3], i], ((1, 256),))
    out.append(("s3At(0)/short", "s3At(uint8[3],uint256)", encode(["uint8[3]", U], [[1, 2, 3], 0])[:96]))
    out.append(("s3Tail/ok", "s3Tail(uint256,uint8[3])", encode([U, "uint8[3]"], [5, [1, 2, 3]])))
    out.append(("s3Tail/hi1", "s3Tail(uint256,uint8[3])", patch(encode([U, "uint8[3]"], [5, [1, 2, 3]]), ((2, 256),))))
    out.append(("s3Tail/short", "s3Tail(uint256,uint8[3])", encode([U, "uint8[3]"], [5, [1, 2, 3]])[:96]))
    return out


# "R": a revert (solc's empty revert or Panic).
EXPECTED = {
    "boNever/ok": 7,
    "boLen/ok": 3,
    "boAt(0)/ok": 11,
    "boAt(1)/ok": 10,
    "boAt(5)/ok": 'R',
    "boSlice(0:1)/ok": 1,
    "boSlice(0:3)/ok": 3,
    "boSlice(2:1)/ok": 'R',
    "boSliceAt(0:1)/ok": 11,
    "boSliceAt(1:3)/ok": 10,
    "boCopy/ok": 103,
    "boEnc/ok": 160,
    "boExt/ok": 203,
    "boEmit/ok": 7,
    "boStore/ok": 303,
    "boInt(0)/ok": 11,
    "boExtInt(0)/ok": 211,
    "boInt(1)/ok": 10,
    "boExtInt(1)/ok": 210,
    "boNever/dirty1": 7,
    "boLen/dirty1": 3,
    "boAt(0)/dirty1": 11,
    "boAt(1)/dirty1": 'R',
    "boAt(5)/dirty1": 'R',
    "boSlice(0:1)/dirty1": 1,
    "boSlice(0:3)/dirty1": 3,
    "boSlice(2:1)/dirty1": 'R',
    "boSliceAt(0:1)/dirty1": 11,
    "boSliceAt(1:3)/dirty1": 'R',
    "boCopy/dirty1": 'R',
    "boEnc/dirty1": 'R',
    "boExt/dirty1": 'R',
    "boEmit/dirty1": 'R',
    "boStore/dirty1": 'R',
    "boInt(0)/dirty1": 11,
    "boExtInt(0)/dirty1": 'R',
    "boInt(1)/dirty1": 'R',
    "boExtInt(1)/dirty1": 'R',
    "boNever/off_2^64": 'R',
    "boNever/len_past": 'R',
    "boNever/len_2^64": 'R',
    "u8At(0)/hi1": 1,
    "eAt(0)/e3": 0,
    "addrAt(0)/top1": 97433442488726861213578988847752201310395502865,
    "u8At(1)/hi1": 'R',
    "eAt(1)/e3": 'R',
    "addrAt(1)/top1": 'R',
    "nInLen(0)/off1_2^64": 2,
    "nInLen(1)/off1_2^64": 'R',
    "nAt(0,1)/off1_past": 2,
    "nAt(1,0)/off1_past": 'R',
    "dB/ok": 11,
    "dB/b2": 'R',
    "dB/e3": 11,
    "dB/offd_2^64": 11,
    "dE/ok": 1,
    "dE/b2": 1,
    "dE/e3": 'R',
    "dE/offd_2^64": 1,
    "dDLen/ok": 2,
    "dDLen/b2": 2,
    "dDLen/e3": 2,
    "dDLen/offd_2^64": 'R',
    "s3At(0)/hi1": 1,
    "s3At(1)/hi1": 'R',
    "s3At(0)/short": 'R',
    "s3Tail/ok": 6,
    "s3Tail/hi1": 6,
    "s3Tail/short": 'R',
}


def test_lazy_calldata(harness):
    app = harness.deploy(harness.compile(SOURCE, extra_args=["--contract-abi", "evm"]), "LazyCalldata")
    mismatches = []
    for name, signature, body in cases():
        result = harness.call_raw(app, evm_selector(signature), extra_args=(body,),
            extra_fee=60_000, budget_pool=8, allow_revert=True)
        if result.reverted and result.failure != "revert":
            got = result.failure
        elif result.reverted:
            got = "R" if not result.revert_data else "R:" + result.revert_data.hex()
        elif result.logs and result.logs[-1][:4] == PREFIX:
            got = int.from_bytes(result.logs[-1][4:36], "big")
        else:
            got = "no return"
        if got != EXPECTED[name]:
            mismatches.append((name, EXPECTED[name], got, result.fail_message))
    assert not mismatches, mismatches
