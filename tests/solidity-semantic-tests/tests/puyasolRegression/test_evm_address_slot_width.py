"""Under the EVM profile an address alone in its storage slot is solc's 160-bit field: a read takes the low 160
bits of the word, a write keeps the other 96, and a copy to memory takes the low 160 bits of each element. The slot
is filled by assembly first. Expectations: solc 0.8.38 (1835d247) on py-evm, legacy and via-IR."""

import pytest

from framework.evm import evm_call

LOW_160 = "0x" + "ff" * 20
KEPT = bytes.fromhex("ffffffffffffffffffffffff0000000000000000000000000000000000001234")
# The state variable, an element of a dynamic array, of a fixed array, and a mapping value.
PLACES = [0, 1, 2, 3]


@pytest.fixture(params=[False, True], ids=["legacy", "via-ir"])
def app(request, harness):
    artifacts = harness.compile("puyasolRegression/contracts/evm/address_slot_width.sol",
                                via_yul_behavior=request.param, extra_args=["--contract-abi", "evm"])
    return harness.deploy(artifacts, "AddressSlotWidth", fund_wei=2_000_000)


@pytest.mark.parametrize("place", PLACES)
def test_a_read_takes_the_low_160_bits(harness, app, place):
    read, is_low_160 = evm_call(harness, app, "readAfterFullWord(uint256)", (place,), ("address", "bool"))
    assert (read.lower(), is_low_160) == (LOW_160, True)


@pytest.mark.parametrize("place", PLACES)
def test_a_write_keeps_the_other_96_bits(harness, app, place):
    assert evm_call(harness, app, "writeAfterFullWord(uint256)", (place,), ("bytes32",)) == (KEPT,)


def test_a_copy_to_memory_takes_the_low_160_bits(harness, app):
    copied = evm_call(harness, app, "copiesAfterFullWord()", (), ("address", "address"))
    assert tuple(item.lower() for item in copied) == (LOW_160, LOW_160)
