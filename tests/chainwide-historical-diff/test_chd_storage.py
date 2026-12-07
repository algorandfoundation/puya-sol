"""Guards for the two harness faults Aave's replay exposed.

Both produced findings that looked like compiler divergences and were not:

* an AVM account narrowed by a Solidity `address` was rendered at its full 32
  bytes, so it showed raw hex against the EVM leg's symbols;
* the post-replay probe phase was pinned on neither leg, so every accruing view
  drifted by a uniform fraction of the window.
"""
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent))

from chd_common import probe_clock_target, symbol  # noqa: E402
from chd_storage import KeyEvidence  # noqa: E402

# A real deterministic sender account (sha256("chd-algo-sender-1") -> ed25519
# pubkey). The leading 12 bytes are exactly what a Solidity `address` drops —
# mistaking the surviving 20 for a mainnet address is what made this look like
# a value divergence rather than a key-form one.
ACCOUNT = (bytes.fromhex("baeed519e049e1d89eccb336")
           + bytes.fromhex("6951f789db4c6aea442069372796240e9632051a"))
NARROWED = bytes(12) + ACCOUNT[-20:]


def _evidence(syms):
    return KeyEvidence([], {}, syms)


def test_address_label_matches_the_narrowed_account():
    ev = _evidence({symbol(1): ACCOUNT})
    assert ev.address_label(NARROWED) == symbol(1)
    assert ev.address_label(ACCOUNT) == symbol(1)


def test_address_label_rejects_an_unrelated_word():
    ev = _evidence({symbol(1): ACCOUNT})
    assert ev.address_label(bytes(12) + bytes(range(20))) is None
    # A full-width blob that merely shares the low 20 bytes is NOT the account:
    # narrowing only applies to a word whose top 12 bytes were zeroed.
    assert ev.address_label(b"\x01" * 12 + ACCOUNT[-20:]) is None


def test_probe_clock_target_is_one_past_the_last_entry():
    assert probe_clock_target({0: 100, 1: 105, 2: 104}) == 106


def test_probe_clock_target_is_zero_without_a_schedule():
    assert probe_clock_target({}) == 0


@pytest.mark.parametrize("nested", [False, True])
def test_array_values_seed_mapping_keys(nested):
    """Plain arrays and arrays of structs seed mapping keys once frozen."""
    from chd_storage import EvmStorageReader
    from Crypto.Hash import keccak

    types = {
        "num": {"encoding": "inplace", "label": "uint256", "numberOfBytes": "32"},
        "pair": {"encoding": "inplace", "label": "struct T.Pair", "numberOfBytes": "64",
                 "members": [{"label": name, "slot": str(slot), "offset": 0, "type": "num"}
                             for slot, name in enumerate(("a", "b"))]},
        "arr": {"encoding": "dynamic_array", "label": "T.Pair[]" if nested else "uint256[]",
                "numberOfBytes": "32", "base": "pair" if nested else "num"},
        "map": {"encoding": "mapping", "label": "mapping(uint256 => uint256)",
                "numberOfBytes": "32", "key": "num", "value": "num"},
    }
    layout = {"types": types, "storage": [
        {"label": "positions", "slot": "0", "offset": 0, "type": "map"},
        {"label": "values", "slot": "1", "offset": 0, "type": "arr"}]}
    kec = lambda data: keccak.new(digest_bits=256, data=data).digest()  # noqa: E731
    array_slot = int.from_bytes(kec((1).to_bytes(32, "big")), "big")
    words = {1: (1 if nested else 2).to_bytes(32, "big"),
             array_slot: (8).to_bytes(32, "big"),
             array_slot + 1: (9).to_bytes(32, "big")}
    for key in (8, 9):
        slot = int.from_bytes(kec(key.to_bytes(32, "big") + bytes(32)), "big")
        words[slot] = (key + 10).to_bytes(32, "big")
    ev = _evidence({})
    evm_reader = EvmStorageReader(layout, lambda slot: words.get(slot, bytes(32)), ev, kec)
    assert evm_reader.read(lambda raw: raw)["maps"]["positions"] == {}
    ev.freeze()
    assert evm_reader.read(lambda raw: raw)["maps"]["positions"] == {"#8": 18, "#9": 19}


def test_runtime_struct_array_evidence_does_not_confuse_members_and_elements():
    ev = _evidence({})
    ev.types = {
        "n": {"label": "uint256"}, "b": {"label": "bytes2"},
        "s": {"members": [{"type": "n"}, {"type": "b"}]},
    }
    ev.add_runtime({"base": "s"}, [[8, "0xabcd"], [9, "0xef01"]])
    assert [c.value for c in ev.candidates(ev.types["n"])] == [0, 1, 2, 3, 8, 9]
    assert [c.value for c in ev.candidates(ev.types["b"])] == [b"\0\0", b"\xab\xcd", b"\xef\x01"]


def test_frozen_probe_keys_replace_local_discoveries_and_relocate_symbols():
    evm = _evidence({"«D0»": NARROWED})
    evm.add_runtime({"label": "uint256"}, 479)
    evm.add_runtime({"label": "bytes32"}, "0x" + NARROWED.hex())
    avm_address = bytes(24) + (9002).to_bytes(8, "big")
    avm = _evidence({"«D0»": avm_address})
    avm.add_runtime({"label": "uint256"}, 1005)
    avm.freeze(evm.export_keys())
    avm.add_runtime({"label": "uint256"}, 1006)
    assert [c.value for c in avm.candidates({"label": "uint256"})] == [0, 1, 2, 3, 479]
    assert [c.value for c in avm.candidates({"label": "bytes32"})] == [bytes(32), avm_address]
    assert avm.export_keys() == evm.export_keys()
    with pytest.raises(ValueError, match="version"):
        avm.freeze({"version": 2})
