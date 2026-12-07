"""More storage fixes; expectations from legacy solc 0.8 on py-evm.

mapping keys skipped the conversion to the key type (a hex literal bytes4 key hashed
right-aligned, a narrower signed key zero-extended, a string literal bytes32 key refused).
RT1 a constant assembly slot inside a dynamic array's data or a mapping value, and RT2 a
re-point straddling 2^64, split storage from typed access under anchor boxes. RT3 an all-zero
struct span allocated boxes. RT4 a forged array length misreported `.slot`.
"""
from Crypto.Hash import keccak

from framework.compile import compile_sol

SOURCE = "puyasolRegression/contracts/storage_fixes_2.sol"


def _deploy(harness, name):
    return harness.deploy(harness.compile(SOURCE), name)


def test_mapping_keys_convert_to_the_key_type(harness):
    app = _deploy(harness, "MappingKeyConversion")
    assert harness.call(app, "supportsInterface(bytes4)", bytes.fromhex("01ffc9a7")).abi_return is True
    assert harness.call(app, "role(bytes32)", b"ADMIN".ljust(32, b"\0")).abi_return == 7
    harness.call(app, "setNarrow(int8)", -1)
    assert harness.call(app, "getWide(int256)", -1).abi_return == 1


def test_constant_slots_inside_hashed_objects(harness):
    app = _deploy(harness, "ConstantSlotInsideArray")
    harness.call(app, "fill()")
    assert harness.call(app, "rd()").abi_return == [11, 22, 55]
    harness.call(app, "wr()")
    assert harness.call(app, "typed()").abi_return == [99, 55]
    app = _deploy(harness, "RepointInsideArray")
    harness.call(app, "fill()")
    assert harness.call(app, "rd()").abi_return == [22, 33]
    harness.call(app, "wr()")
    assert harness.call(app, "typed()").abi_return == 77


def test_repoint_across_slot_2_64(harness):
    app = _deploy(harness, "RepointStraddles")
    harness.call(app, "w(uint256)", 5)
    assert harness.call(app, "r()").abi_return == [5, 6, 6]
    harness.call(app, "wAsm(uint256)", 9)
    assert harness.call(app, "r()").abi_return == [5, 9, 9]


def test_zero_span_allocates_nothing(harness):
    app = _deploy(harness, "ZeroSpan")
    harness.call(app, "zeroAssign(uint256)", 3)
    assert harness.localnet.algod.application_boxes(app.app_id).get("boxes", []) == []
    assert harness.call(app, "get(uint256)", 3).abi_return == [0, 0, 0]


def test_forged_length_keeps_evm_slots(harness):
    app = _deploy(harness, "ForgedLength")
    harness.call(app, "forge()")
    index = 2 ** 52
    harness.call(app, "w(uint256,uint256)", index, 7)
    assert harness.call(app, "r(uint256)", index).abi_return == 7
    base = int.from_bytes(keccak.new(digest_bits=256, data=bytes(32)).digest(), "big")
    assert harness.call(app, "slotOf(uint256)", index).abi_return == (base + index * 4096) % 2 ** 256


def test_storage_slot_patterns_keep_anchor_boxes(harness, tmp_path):
    artifacts = compile_sol(harness.resolve_sol_path(SOURCE), tmp_path / "out")
    log = (tmp_path / "out" / "puya-sol.log")
    assert not log.exists() or "SlotPatterns: " not in log.read_text()
    app = _deploy(harness, "SlotPatterns")
    name = "a long enough name that uses the long storage form"
    harness.call(app, "setName(string)", name)
    assert harness.call(app, "getName()").abi_return == name
    _, owner = __import__("algosdk").account.generate_account()
    harness.call(app, "setPacked(address,uint256,uint128,uint64)", owner, 5, 1000, 99)
    assert harness.call(app, "getPacked(address,uint256)", owner, 5).abi_return == [1000, 99, 7]
    harness.call(app, "bump(address,uint256)", owner, 5)
    assert harness.call(app, "getPacked(address,uint256)", owner, 5).abi_return == [1000, 99, 8]
    harness.call(app, "add(address,uint256)", owner, 4)
    assert harness.call(app, "get(address)", owner).abi_return == [4, 1]
