"""Storage reader for AVM replays (solc's slot layout in boxes).

The physical boxes reconstruct a slot→word map. Logical traversal is delegated
to the same recursive solc-layout reader used by the EVM leg.
"""
from __future__ import annotations

from Crypto.Hash import keccak as _keccak_mod

from chd_box_source import AlgodBoxSource, slot_map_from_boxes
from chd_common import bytes32_mapping_key_candidates
from chd_storage import (EvmStorageReader, KeyCandidate, KeyEvidence,
                         canonical_raw_word, evm_key_bytes, grouped_uncovered_slots)


def _kec(data: bytes) -> bytes:
    digest = _keccak_mod.new(digest_bits=256)
    digest.update(data)
    return digest.digest()


def read_slot_map(algod, app_id) -> dict[int, bytes] | None:
    """Reconstruct nonzero EVM words from the app's page boxes;
    None when the boxes could not all be read."""
    try:
        return slot_map_from_boxes(AlgodBoxSource(algod, app_id))
    except Exception:
        return None


def read_slot_storage(slotmap: dict[int, bytes] | None, layout: dict, syms: dict,
                      fold, calls, fns=None, snapshots=None,
                      getters=None, probe_keys=None, blind_slots=()) -> dict:
    """Walk the reconstructed words through the shared recursive reader.

    `blind_slots` are the EVM peer's written-but-unread slots; a complete
    `slotmap` reports each one's word, absent meaning zero. None = unreadable.
    """
    complete = slotmap is not None
    slotmap = slotmap or {}
    extras = bytes32_mapping_key_candidates(
        calls, fns or {}, _kec, snapshots, getters)
    evidence = KeyEvidence(calls, fns or {}, syms, extras)
    if probe_keys is not None:
        evidence.freeze(probe_keys)

    def slot_mode_key(candidate: KeyCandidate, type_doc: dict) -> bytes:
        label = str(type_doc.get("label") or "")
        # Address mapping KEYS live in the 160-bit namespace (bzero12 ++
        # low-20) — the compiler's EVM-faithful keccak preimage. The old
        # full-32-byte form predates the namespace work and orphaned every
        # derived entry whose symbol carried a raw AVM account (the creator/
        # dep symbols: AccessControl _roles member misses). Identity-form
        # candidates pass through unchanged.
        if label == "address" or label.startswith("contract "):
            raw = bytes(candidate.value)
            return bytes(12) + raw[-20:]
        return evm_key_bytes(candidate, type_doc, _kec)

    reader = EvmStorageReader(
        layout, lambda slot: slotmap.get(slot, bytes(32)), evidence, _kec,
        written_slots=set(slotmap), mapping_key_encoder=slot_mode_key,
        full_word_addresses=True)
    storage = reader.read(fold)
    unattributed = sorted(set(slotmap) - set(reader.seen))
    storage["maps"]["__unattributed_boxes__"] = len(unattributed)
    storage["maps"]["__unattributed_box_groups__"] = grouped_uncovered_slots(
        unattributed, {}, calls)
    # Raw words for the differ to compare against the EVM leg's blind slots.
    raw = set(unattributed) | ({int(slot) for slot in blind_slots} if complete else set())
    storage["raw_slots"] = {
        str(slot): canonical_raw_word(slotmap.get(slot, bytes(32)), fold)
        for slot in sorted(raw)}
    storage["coverage"] = {
        "slots_total": len(slotmap),
        "typed_slots": len(set(slotmap) & set(reader.seen)),
        "unattributed": len(unattributed),
        "unattributed_slots": [str(slot) for slot in unattributed],
    }
    return storage
