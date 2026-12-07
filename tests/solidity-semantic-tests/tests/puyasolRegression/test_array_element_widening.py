"""A copy of a memory or calldata array into storage converts each element when the target's element type is wider:
`bytesN` widening, integer arrays nested in arrays, a static source of more than 256 elements, a static source into a
dynamic target, and the push, index and mapping targets. Values from solc 0.8.39 on py-evm, the same under both code
generators."""
from framework.dual import dual_call

SOURCE = "puyasolRegression/contracts/array_element_widening.sol"


def b(text):
    return bytes.fromhex(text)


CALLS = (  # signature, arguments, return type, value; in order, as rows accumulate
    ("fromMemory(bytes2[])", ([b("ffee"), b("0001"), b("8000")],), "bytes4[]",
     (b("ffee0000"), b("00010000"), b("80000000"))),
    ("fromCalldata(bytes2[])", ([b("aabb"), b("0102")],), "bytes4[]", (b("aabb0000"), b("01020000"))),
    ("fromNew()", (), "bytes4[]", (b("ffee0000"), b("01020000"))),
    ("toMember(bytes2[])", ([b("aabb"), b("0102")],), "bytes4[]", (b("aabb0000"), b("01020000"))),
    ("toWord(bytes1[])", ([b("aa"), b("01")],), "bytes32[]", (b("aa") + bytes(31), b("01") + bytes(31))),
    ("toPairs(uint8[2][])", ([[1, 2], [3, 4]],), "uint256[2][]", ((1, 2), (3, 4))),
    ("toPairsFromCalldata(uint8[2][])", ([[5, 6], [7, 8]],), "uint256[2][]", ((5, 6), (7, 8))),
    ("toNested(uint8[][])", ([[7], [8, 9]],), "uint256[][]", ((7,), (8, 9))),
    ("toNestedBytes(bytes4[][])", ([[b("01020304")], [b("aabbccdd"), b("0000ffff")]],), "bytes8[][]",
     ((b("0102030400000000"),), (b("aabbccdd00000000"), b("0000ffff00000000")))),
    ("fromStaticOfDynamic()", (), "uint256[][]", ((0,), (0, 0, 9))),
    ("fromStaticOfStatic()", (), "uint256[][]", ((1, 2), (3, 4))),
    ("rowsFromStatic()", (), "bytes4[][]", ((b("aabb0000"),), ())),
    ("pushRow(bytes2[])", ([b("1122"), b("3344")],), "bytes4[][]",
     ((b("aabb0000"),), (), (b("11220000"), b("33440000")))),
    ("setLastRow(bytes2[])", ([b("5566")],), "bytes4[][]",
     ((b("aabb0000"),), (), (b("11220000"), b("33440000")), (b("55660000"),))),
    ("setKey(bytes2[])", ([b("7788"), b("99aa"), b("bbcc")],), "bytes4[]",
     (b("77880000"), b("99aa0000"), b("bbcc0000"))),
)


def test_copies_into_storage_convert_each_element(harness, via_ir, profile):
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, "ArrayElementWidening", extra_funding_microalgos=20_000_000)
    for signature, arguments, returns, expected in CALLS:
        assert dual_call(harness, app, profile, signature, arguments, (returns,), extra_fee=120_000,
                         budget_pool=12) == (expected,), signature
    assert dual_call(harness, app, profile, "toLong()", (), ("bytes4", "bytes4", "bytes4"), extra_fee=240_000,
                     budget_pool=24) == (b("ffee0000"), bytes(4), b("01020000"))
