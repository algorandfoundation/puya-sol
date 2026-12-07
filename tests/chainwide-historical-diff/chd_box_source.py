"""Pluggable box sources for the slot reader.

`slot_map_from_boxes` turns an app's boxes, a plain ``Mapping[bytes, bytes]``
(box name → content), into the slot → word map `chd_slot_reader.read_slot_storage`
walks. Where that mapping comes from is this module's job, so the reader runs
the same way over LocalNet (algod) and over avm-prover's oracle (a carried
``boxes_after`` state), with no chain client in the loop for the latter.
"""
from __future__ import annotations

import base64
from collections.abc import Mapping
from typing import Iterator

SLOTS_PER_PAGE = 64


class BoxSource(Mapping):
    """Read-only ``name → content`` view over one app's boxes."""

    def __init__(self, values: dict[bytes, bytes]):
        self._values = dict(values)

    def __getitem__(self, name: bytes) -> bytes:
        return self._values[name]

    def __iter__(self) -> Iterator[bytes]:
        return iter(self._values)

    def __len__(self) -> int:
        return len(self._values)

    def snapshot(self) -> dict[bytes, bytes]:
        return dict(self._values)


class DictBoxSource(BoxSource):
    """A box set already in hand (tests, synthetic fixtures)."""


class AlgodBoxSource(BoxSource):
    """Every box of ``app_id`` fetched through algod — the LocalNet lane.

    Any read failure propagates: a skipped box would read as zero words.
    """

    def __init__(self, algod, app_id: int):
        names = [base64.b64decode(item["name"])
                 for item in (algod.application_boxes(app_id).get("boxes") or [])]
        super().__init__({name: base64.b64decode(algod.application_box_by_name(app_id, name)["value"])
                          for name in names})


class OracleBoxSource(BoxSource):
    """Boxes from avm-prover oracle state: ``boxes_after`` / ``OracleState.boxes``
    entries (``{"key": hex, "bytes": hex[, "app": id]}``).

    ``app`` selects a foreign app's boxes; None keeps the current app's (entries
    without an ``app`` field, or ``app`` 0).
    """

    def __init__(self, entries, app: int | None = None):
        values: dict[bytes, bytes] = {}
        for item in entries or []:
            owner = int(item.get("app") or 0)
            if app is None and owner not in (0, 9001):
                continue
            if app is not None and owner != app:
                continue
            values[bytes.fromhex(item["key"])] = bytes.fromhex(item.get("bytes") or "")
        super().__init__(values)


def slot_map_from_boxes(box_values: Mapping) -> dict[int, bytes]:
    """Slot-storage page boxes → nonzero ``slot → 32-byte word``.

    A page box is named by the 32 bytes of its first slot (a slot with its low 6
    bits cleared) and holds a range of its 64 words: from word 0 when its length
    is a multiple of 32, else from the word its first byte names
    (docs: storage-format.md).
    """
    out: dict[int, bytes] = {}
    for name, raw in box_values.items():
        if len(name) != 32:
            continue
        first = int.from_bytes(name, "big")
        if len(raw) % 32 == 1:
            first, raw = first + raw[0], raw[1:]
        for index in range(len(raw) // 32):
            word = raw[index * 32:(index + 1) * 32]
            if any(word):
                out[first + index] = word
    return out
