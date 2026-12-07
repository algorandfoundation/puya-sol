"""chd_box_source: the readers' box mapping from algod, an oracle state, or a dict."""
import base64
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from chd_box_source import (AlgodBoxSource, DictBoxSource, OracleBoxSource,  # noqa: E402
                            slot_map_from_boxes)
from chd_slot_reader import read_slot_map  # noqa: E402

PAGE = bytes(32) + (7).to_bytes(32, "big") + bytes(32 * 62)
SPARSE_NAME = (2 ** 200).to_bytes(32, "big")
BOXES = {bytes(32): PAGE, SPARSE_NAME: (9).to_bytes(32, "big"),
         b"@puya-sol/2:" + b"0" * 42: b"\x00\x00"}


class _Algod:
    def application_boxes(self, app_id):
        return {"boxes": [{"name": base64.b64encode(n).decode()} for n in BOXES]}

    def application_box_by_name(self, app_id, name):
        return {"value": base64.b64encode(BOXES[name]).decode()}


def test_algod_source_is_a_mapping_of_every_box():
    src = AlgodBoxSource(_Algod(), 1)
    assert dict(src) == BOXES and src.snapshot() == BOXES


def test_an_unreadable_box_makes_the_slot_map_unavailable():
    class _Flaky(_Algod):
        def application_box_by_name(self, app_id, name):
            if name == SPARSE_NAME:
                raise ConnectionError("box vanished")
            return super().application_box_by_name(app_id, name)
    assert read_slot_map(_Flaky(), 1) is None


def test_slot_map_matches_the_algod_slot_reader():
    assert slot_map_from_boxes(DictBoxSource(BOXES)) == read_slot_map(_Algod(), 1)
    assert slot_map_from_boxes(BOXES) == {1: (7).to_bytes(32, "big"),
                                          2 ** 200: (9).to_bytes(32, "big")}


def test_page_words_are_consecutive_slots():
    """A page from word 0 (length 32·n), and one holding a range from the word its start byte names."""
    base = 2 ** 256 - 64
    boxes = {base.to_bytes(32, "big"):
             (5).to_bytes(32, "big") + bytes(32) + (6).to_bytes(32, "big"),
             (base - 64).to_bytes(32, "big"): bytes([3]) + (7).to_bytes(32, "big") + (8).to_bytes(32, "big")}
    assert slot_map_from_boxes(boxes) == {base: (5).to_bytes(32, "big"),
                                          base + 2: (6).to_bytes(32, "big"),
                                          base - 61: (7).to_bytes(32, "big"),
                                          base - 60: (8).to_bytes(32, "big")}


def test_oracle_source_keeps_the_current_app_only():
    entries = [{"key": SPARSE_NAME.hex(), "bytes": "09"},
               {"app": 7001, "key": "aa", "bytes": "bb"}]
    assert dict(OracleBoxSource(entries)) == {SPARSE_NAME: b"\x09"}
    assert dict(OracleBoxSource(entries, app=7001)) == {b"\xaa": b"\xbb"}
