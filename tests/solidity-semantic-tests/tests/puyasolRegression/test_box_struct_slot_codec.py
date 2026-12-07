"""Yul `sstore`/`sload` on a box-held struct's `.slot` use the named dispatcher's slot word codec.

Address, bytesN, signed, bool and enum fields round-trip through the EVM word (previously a compile
error for anything but exact-width integers and bools). Expectations: legacy and via-IR solc 0.8.34.
EVM profile: an address packed beside other fields has no algorand-address form.
"""
import pytest

from framework.dual import invoke

SOURCE = "puyasolRegression/contracts/evm/box_struct_slot_codec.sol"
WORDS = {
    1: ("00000000" "02" "01" "fffb" "deadbeef" + "00" * 18 + "1234", 0x1234, "deadbeef", -5, True, 2),
    2: ("00000000" "01" "00" "0007" "cafe0000" + "00" * 19 + "99", 0x99, "cafe0000", 7, False, 1),
}
MODES = [
    pytest.param({"via_yul_behavior": True}, id="via-ir"),
]
FIELDS = ["uint256", "address", "bytes4", "int16", "bool", "uint8"]


@pytest.mark.parametrize("mode", MODES)
def test_box_struct_slot_word_round_trips_every_field_type(harness, mode):
    app = harness.deploy(harness.compile(SOURCE, extra_args=["--contract-abi", "evm"], **mode), "BoxStructSlotCodec")
    for key, (word, owner, tag, delta, flag, kind) in WORDS.items():
        back, got_owner, got_tag, got_delta, got_flag, got_kind = invoke(
            harness, app, "evm", "put(uint256,uint256)", [key, int(word, 16)], FIELDS)
        assert (back, int(got_owner, 16), got_tag, got_delta, got_flag, got_kind) == (
            int(word, 16), owner, bytes.fromhex(tag), delta, flag, kind)
    assert invoke(harness, app, "evm", "setThenLoad(uint256)", [3]) == (int(WORDS[1][0], 16),)
