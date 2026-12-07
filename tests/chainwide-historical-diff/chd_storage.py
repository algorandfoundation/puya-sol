"""Type-directed storage coverage for chainwide differential replays.

solc ``storageLayout`` describes Solidity containers recursively. This module
owns the shared key evidence and the recursive layout reader over a slot →
word function; the EVM leg reads chain storage through it and
:mod:`chd_slot_reader` reads the AVM leg's slot boxes through it.
"""
from __future__ import annotations

import itertools
import json
import re
from dataclasses import dataclass
from typing import Any, Callable, Iterable


@dataclass(frozen=True)
class KeyCandidate:
    label: str
    value: Any
    contexts: frozenset[int] = frozenset()


def canonical_abi_type(spec: dict) -> str:
    typ = str(spec.get("type") or "")
    if typ.startswith("tuple"):
        body = "(" + ",".join(canonical_abi_type(c)
                               for c in spec.get("components") or []) + ")"
        return body + typ[len("tuple"):]
    return typ


def _array_element_spec(spec: dict) -> dict | None:
    typ = str(spec.get("type") or "")
    match = re.match(r"^(.*)\[(\d*)\]$", typ)
    if not match:
        return None
    return {**spec, "type": match.group(1)}


def _marker_key(value: Any) -> str:
    return json.dumps(value, sort_keys=True, separators=(",", ":"))


def type_contains_mapping(types: dict, type_id: str, seen: set[str] | None = None) -> bool:
    if not type_id or type_id in (seen or set()):
        return False
    seen = set(seen or ()) | {type_id}
    doc = types.get(type_id, {})
    if doc.get("encoding") == "mapping":
        return True
    if doc.get("base") and type_contains_mapping(types, doc["base"], seen):
        return True
    return any(type_contains_mapping(types, member.get("type"), seen)
               for member in doc.get("members") or [])


def collect_aggregate_maps(types: dict, type_id: str, value: Any, label: str,
                           out: dict, declared: list[str]) -> None:
    """Flatten the mapping members of an aggregate root into name-keyed maps.

    A struct or array root that holds mappings (a top-level EnumerableSet, a
    `Pool[]` of mapping structs) is not itself a map, so the differ never saw
    its entries. Both legs walk the same solc type tree, so labels such as
    `holders._inner._positions` and `pools[2].owed` align one-for-one.
    """
    if not type_contains_mapping(types, type_id):
        return
    doc = types.get(type_id, {})
    if doc.get("encoding") == "mapping":
        out[label] = value if isinstance(value, dict) else {}
        declared.append(label)
        return
    members = doc.get("members") or []
    if members:
        items = list(value) if isinstance(value, (list, tuple)) else []
        for index, member in enumerate(members):
            item = items[index] if index < len(items) else None
            collect_aggregate_maps(types, member.get("type"), item,
                                   f"{label}.{member.get('label')}", out, declared)
        return
    if doc.get("base"):
        items = list(value) if isinstance(value, (list, tuple)) else []
        for index, item in enumerate(items):
            collect_aggregate_maps(types, doc["base"], item, f"{label}[{index}]",
                                   out, declared)


class KeyEvidence:
    """Bounded, typed key candidates derived from replay evidence.

    Candidates are collected recursively from calldata rather than from a
    fixed mapping depth or a contract-specific list.  ``syms`` supplies the
    chain-local bytes for address symbols, while labels remain identical on
    both legs. Runtime values discovered in arrays/structs can be fed back into
    the pool, which is what lets a set's value array seed its position map.
    """

    def __init__(self, calls: list[dict], fns: dict, syms: dict[str, bytes],
                 bytes32_extras: Iterable[str] = ()):
        self.calls = calls or []
        self.fns = fns or {}
        self.syms = syms
        self.frozen = False
        self._numbers: dict[int, set[int]] = {}
        self._blobs: dict[int, set[bytes]] = {}
        self._strings: dict[str, set[int]] = {}
        self._address_contexts: dict[str, set[int]] = {
            label: set() for label in syms
        }
        self._collect_calls()
        for item in bytes32_extras:
            try:
                raw = bytes.fromhex(str(item).removeprefix("0x"))
            except ValueError:
                continue
            if len(raw) == 32:
                self._blobs.setdefault(32, set()).add(raw)

    def _collect_calls(self) -> None:
        for index, call in enumerate(self.calls):
            sender = call.get("sender") or {}
            if isinstance(sender, dict) and set(sender) == {"__addr__"}:
                from chd_common import symbol
                self._address_contexts.setdefault(
                    symbol(sender["__addr__"]), set()).add(index)
            inputs = ((self.fns.get(call.get("sig")) or {}).get("inputs") or [])
            for value, spec in zip(call.get("args") or [], inputs):
                self._collect_value(value, spec, index)

    def _collect_value(self, value: Any, spec: dict, context: int) -> None:
        elem = _array_element_spec(spec)
        if elem is not None:
            for item in value or []:
                self._collect_value(item, elem, context)
            return
        typ = str(spec.get("type") or "")
        if typ == "tuple":
            for item, component in zip(value or [], spec.get("components") or []):
                self._collect_value(item, component, context)
            return
        if typ == "address" and isinstance(value, dict) \
                and set(value) == {"__addr__"}:
            from chd_common import symbol
            self._address_contexts.setdefault(
                symbol(value["__addr__"]), set()).add(context)
            return
        if re.fullmatch(r"u?int\d*", typ) and type(value) is int:
            self._numbers.setdefault(value, set()).add(context)
            return
        if typ == "bool" and isinstance(value, bool):
            self._numbers.setdefault(int(value), set()).add(context)
            return
        if typ.startswith("bytes") and isinstance(value, dict) \
                and set(value) == {"__b__"}:
            try:
                raw = bytes.fromhex(value["__b__"])
            except ValueError:
                return
            self._blobs.setdefault(len(raw), set()).add(raw)
            return
        if typ in ("string", "bytes") and isinstance(value, str):
            self._strings.setdefault(value, set()).add(context)

    @staticmethod
    def _kind(type_doc: dict) -> tuple[str, int | None]:
        label = str(type_doc.get("label") or "")
        if label == "address" or label.startswith("contract "):
            return "address", 20
        match = re.match(r"^uint(\d*)", label)
        if match:
            return "uint", int(match.group(1) or 256)
        match = re.match(r"^int(\d*)", label)
        if match:
            return "int", int(match.group(1) or 256)
        match = re.match(r"^bytes(\d+)$", label)
        if match:
            return "bytes", int(match.group(1))
        if label == "bool":
            return "bool", 8
        if label.startswith("enum "):
            return "uint", int(type_doc.get("numberOfBytes", 1)) * 8
        if label == "string":
            return "string", None
        if label == "bytes":
            return "dynamic-bytes", None
        return "unknown", None

    def address_label(self, raw: bytes) -> str | None:
        """Symbol for a 32-byte word holding an address, or None.

        Matches the registry bytes themselves AND their low-20 narrowing, since
        that is the form an AVM account takes once it has passed through a
        Solidity `address`. Requiring an exact 32-byte hit left every
        sender-held value rendering as raw hex while the EVM leg showed a
        symbol — two spellings of one account, reported as a divergence.
        """
        raw = bytes(raw)
        if len(raw) != 32:
            return None
        narrowed = raw[:12] == b"\0" * 12
        for label, value in self.syms.items():
            value = bytes(value)
            if value == raw or (narrowed and value[-20:] == raw[-20:]):
                return label
        return None

    def candidates(self, type_doc: dict) -> list[KeyCandidate]:
        kind, width = self._kind(type_doc)
        out: list[KeyCandidate] = []
        if kind == "address":
            for label, raw in self.syms.items():
                out.append(KeyCandidate(
                    label, bytes(raw),
                    frozenset(self._address_contexts.get(label) or ())))
            return out
        if kind in ("uint", "int", "bool"):
            numbers = dict(self._numbers)
            # Zero is meaningful for every Solidity key type; 1..3 cover
            # constructor-created sentinel/default domains without depending
            # on a particular contract. They are candidates, not assumptions:
            # absent derived locations are discarded by the readers.
            for number in range(4):
                numbers.setdefault(number, set())
            bits = int(width or 256)
            lo = -(1 << (bits - 1)) if kind == "int" else 0
            hi = (1 << (bits - (1 if kind == "int" else 0))) - 1
            for number in sorted(numbers):
                if lo <= number <= hi and (kind != "bool" or number in (0, 1)):
                    out.append(KeyCandidate(
                        f"#{number}", number,
                        frozenset(numbers[number])))
            return out
        if kind == "bytes":
            size = int(width or 0)
            blobs = set(self._blobs.get(size) or ())
            blobs.add(bytes(size))
            for raw in sorted(blobs):
                address_label = (self.address_label(raw)
                                 if size == 32 and any(raw) else None)
                out.append(KeyCandidate(address_label or "0x" + raw.hex(), raw))
            return out
        if kind in ("string", "dynamic-bytes"):
            for value, contexts in sorted(self._strings.items()):
                raw = value.encode() if kind == "string" else bytes.fromhex(
                    value.removeprefix("0x"))
                out.append(KeyCandidate(value, raw, frozenset(contexts)))
        return out

    def add_runtime(self, type_doc: dict, value: Any) -> None:
        """Add typed values discovered while recursively decoding storage."""
        if self.frozen:
            return
        if type_doc.get("members") and isinstance(value, (list, tuple)):
            for member, item in zip(type_doc["members"], value):
                self.add_runtime(getattr(self, "types", {}).get(member["type"], {}), item)
            return
        if type_doc.get("base") and isinstance(value, list):
            base_doc = getattr(self, "types", {}).get(type_doc["base"], {})
            # Readers attach the layout type table before feeding discoveries.
            for item in value:
                self.add_runtime(base_doc, item)
            return
        kind, width = self._kind(type_doc)
        values = value if isinstance(value, list) else [value]
        for item in values:
            if kind in ("uint", "int", "bool") and type(item) is int:
                self._numbers.setdefault(item, set())
            elif kind == "bytes" and isinstance(item, str) and item.startswith("0x"):
                try:
                    raw = bytes.fromhex(item[2:])
                except ValueError:
                    continue
                if len(raw) == int(width or 0):
                    self._blobs.setdefault(len(raw), set()).add(raw)
            elif (kind == "bytes" and isinstance(item, str)
                  and item in self.syms
                  and len(bytes(self.syms[item])) == int(width or 0)):
                raw = bytes(self.syms[item])
                self._blobs.setdefault(int(width or 0), set()).add(raw)
                # Feed the NARROWED word back too. A set of addresses keys its
                # position map by the value it stored, which for an AVM account
                # is the low-20 form — so seeding only the registry bytes finds
                # the set's members and then none of their positions.
                if int(width or 0) == 32:
                    self._blobs[32].add(bytes(12) + raw[-20:])

    def export_keys(self) -> dict:
        """Probe domain only, never expected storage values.

        Address-shaped bytes32 keys retain the registry symbol so the receiving
        leg derives its own address representation, including dependency apps.
        """
        return {"version": 1, "integers": sorted(self._numbers),
                "bytes": sorted({(self.address_label(raw) if any(raw) else None)
                                 or "0x" + raw.hex()
                                 for blobs in self._blobs.values() for raw in blobs}),
                "strings": sorted(self._strings)}

    def freeze(self, keys: dict | None = None) -> None:
        """Fix the same candidate domain on both legs for the comparison pass.

        Runtime discoveries after this point cannot add one-sided probes. Boxes
        or written slots outside the domain remain unaccounted-for in coverage.
        """
        if keys is not None:
            if keys.get("version") != 1:
                raise ValueError("unsupported mapping probe key evidence version")
            numbers = keys["integers"]
            if any(type(number) is not int for number in numbers):
                raise ValueError("mapping probe integers must be integers")
            self._numbers = {n: self._numbers.get(n, set()) for n in numbers}
            self._strings = {s: self._strings.get(s, set()) for s in keys["strings"]}
            self._blobs = {}
            for value in keys["bytes"]:
                raw = (bytes(12) + bytes(self.syms[value])[-20:] if value in self.syms
                       else bytes.fromhex(value.removeprefix("0x")))
                self._blobs.setdefault(len(raw), set()).add(raw)
        self.frozen = True


def evm_key_bytes(candidate: KeyCandidate, type_doc: dict,
                  keccak: Callable[[bytes], bytes]) -> bytes:
    kind, width = KeyEvidence._kind(type_doc)
    if kind == "address":
        return bytes(candidate.value)[-20:].rjust(32, b"\0")
    if kind in ("uint", "bool"):
        return int(candidate.value).to_bytes(32, "big")
    if kind == "int":
        return int(candidate.value).to_bytes(32, "big", signed=True)
    if kind == "bytes":
        return bytes(candidate.value).ljust(32, b"\0")
    if kind in ("string", "dynamic-bytes"):
        return bytes(keccak(bytes(candidate.value)))
    raise ValueError(f"unsupported mapping key type: {type_doc.get('label')}")


def _path_label(parts: tuple[KeyCandidate, ...]) -> str:
    return "->".join(part.label for part in parts)


class EvmStorageReader:
    """Recursive reader over a solc layout and an EVM slot-word function."""

    def __init__(self, layout: dict, word: Callable[[int], bytes],
                 evidence: KeyEvidence, keccak: Callable[[bytes], bytes],
                 written_slots: set[int] | None = None,
                 max_mapping_paths: int = 75_000,
                 mapping_key_encoder: Callable[[KeyCandidate, dict], bytes] | None = None,
                 full_word_addresses: bool = False):
        self.layout = layout
        self.types = layout.get("types") or {}
        self._word_source = word
        self.evidence = evidence
        self.evidence.types = self.types
        self.keccak = keccak
        self.written_slots = written_slots or set()
        self.max_mapping_paths = max_mapping_paths
        self.mapping_key_encoder = mapping_key_encoder
        self.full_word_addresses = full_word_addresses
        self.seen: dict[int, str] = {}
        self.current_root = ""
        self._paths = 0

    def word(self, slot: int, path: str = "") -> bytes:
        self.seen.setdefault(slot, path or self.current_root)
        return bytes(self._word_source(slot)).rjust(32, b"\0")[-32:]

    @staticmethod
    def _decode(raw: bytes, label: str, fold) -> Any:
        if label == "address" or label.startswith("contract "):
            return fold("0x" + raw[-20:].hex())
        if label == "bool":
            return bool(raw[-1] if raw else 0)
        if label.startswith("uint") or label.startswith("enum "):
            return int.from_bytes(raw, "big")
        if label.startswith("int"):
            return int.from_bytes(raw, "big", signed=True)
        if re.match(r"^bytes\d+$", label):
            return "0x" + raw.hex()
        return "0x" + raw.hex()

    def _scalar(self, slot: int, type_doc: dict, fold, *, offset: int = 0,
                path: str = "") -> tuple[Any, bool]:
        word = self.word(slot, path)
        size = int(type_doc.get("numberOfBytes", 32))
        raw = word[32 - offset - size:32 - offset]
        label = type_doc.get("label", "uint256")
        if (self.full_word_addresses
                and (label == "address" or label.startswith("contract "))
                and any(word)):
            whole = fold("0x" + word.hex())
            if not str(whole).startswith("?"):
                return whole, True
        if label == "bytes32" and any(raw):
            address_label = self.evidence.address_label(raw)
            if address_label is not None:
                return address_label, True
        return self._decode(raw, label, fold), any(raw)

    def _array_length(self, type_doc: dict) -> int | None:
        label = str(type_doc.get("label") or "")
        match = re.search(r"\[(\d+)\]$", label)
        if match:
            return int(match.group(1))
        return None

    def _read_array(self, slot: int, type_doc: dict, fold,
                    path: str) -> tuple[Any, bool]:
        dynamic = type_doc.get("encoding") == "dynamic_array"
        if dynamic:
            length_word = self.word(slot, path + ".length")
            length = int.from_bytes(length_word, "big")
            if length > 4096:
                return f"<{length} elements>", True
            base = int.from_bytes(self.keccak(slot.to_bytes(32, "big")), "big")
        else:
            length = self._array_length(type_doc)
            if length is None:
                return None, False
            base = slot
        element = self.types.get(type_doc.get("base"), {})
        size = int(element.get("numberOfBytes", 32))
        packable = (element.get("encoding") == "inplace"
                    and not element.get("members") and size <= 32)
        values, present = [], bool(length) and not dynamic
        for index in range(length):
            if packable:
                per_word = max(1, 32 // max(1, size))
                element_slot = base + index // per_word
                offset = (index % per_word) * size
                value, hit = self._scalar(
                    element_slot, element, fold, offset=offset,
                    path=f"{path}[{index}]")
            else:
                stride = max(1, (size + 31) // 32)
                value, hit = self.read_value(
                    base + index * stride, type_doc.get("base"), fold,
                    f"{path}[{index}]")
            values.append(value)
            present = present or hit
        self.evidence.add_runtime(type_doc, values)
        return values, present or (dynamic and length > 0)

    def _read_bytes(self, slot: int, type_doc: dict,
                    path: str) -> tuple[Any, bool]:
        word = self.word(slot, path)
        if not any(word):
            return "0x", False
        if word[-1] % 2 == 0:
            length = word[-1] // 2
            raw = word[:length]
        else:
            length = (int.from_bytes(word, "big") - 1) // 2
            base = int.from_bytes(self.keccak(slot.to_bytes(32, "big")), "big")
            raw = b"".join(self.word(base + i, f"{path}[{i}]")
                           for i in range((length + 31) // 32))[:length]
        if type_doc.get("label") == "string":
            return raw.decode("utf-8", "replace"), True
        return "0x" + raw.hex(), True

    def _read_struct(self, slot: int, type_doc: dict, fold,
                     path: str) -> tuple[Any, bool]:
        values, present = [], False
        for member in type_doc.get("members") or []:
            member_type = self.types.get(member.get("type"), {})
            member_slot = slot + int(member.get("slot", 0))
            member_path = f"{path}.{member.get('label')}"
            if (member_type.get("encoding") == "inplace"
                    and not member_type.get("members")
                    and not self._array_length(member_type)):
                value, hit = self._scalar(
                    member_slot, member_type, fold,
                    offset=int(member.get("offset", 0)), path=member_path)
            else:
                value, hit = self.read_value(
                    member_slot, member.get("type"), fold, member_path)
            values.append(value)
            present = present or hit
            self.evidence.add_runtime(member_type, value)
        return values, present

    def _read_mapping(self, slot: int, type_doc: dict, fold, path: str,
                      parts: tuple[KeyCandidate, ...] = ()) -> tuple[dict, bool]:
        key_type = self.types.get(type_doc.get("key"), {})
        value_tid = type_doc.get("value")
        value_type = self.types.get(value_tid, {})
        out: dict[str, Any] = {}
        candidates = self.evidence.candidates(key_type)
        if parts and parts[-1].contexts:
            related = [candidate for candidate in candidates
                       if (not candidate.contexts
                           or candidate.contexts & parts[-1].contexts)]
            if related:
                candidates = related
        for candidate in candidates:
            if self._paths >= self.max_mapping_paths:
                break
            self._paths += 1
            key = (self.mapping_key_encoder(candidate, key_type)
                   if self.mapping_key_encoder
                   else evm_key_bytes(candidate, key_type, self.keccak))
            derived = int.from_bytes(
                self.keccak(key + slot.to_bytes(32, "big")), "big")
            next_parts = parts + (candidate,)
            if value_type.get("encoding") == "mapping":
                nested, hit = self._read_mapping(
                    derived, value_type, fold, path, next_parts)
                if hit:
                    out.update(nested)
                continue
            value, hit = self.read_value(
                derived, value_tid, fold,
                f"{path}[{_path_label(next_parts)}]")
            if hit:
                out[_path_label(next_parts)] = value
        return out, bool(out)

    def read_value(self, slot: int, type_id: str, fold,
                   path: str) -> tuple[Any, bool]:
        type_doc = self.types.get(type_id, {})
        encoding = type_doc.get("encoding")
        if encoding == "mapping":
            return self._read_mapping(slot, type_doc, fold, path)
        if encoding == "dynamic_array" or self._array_length(type_doc) is not None:
            return self._read_array(slot, type_doc, fold, path)
        if encoding == "bytes":
            return self._read_bytes(slot, type_doc, path)
        if encoding == "inplace" and type_doc.get("members"):
            return self._read_struct(slot, type_doc, fold, path)
        return self._scalar(slot, type_doc, fold, path=path)

    def read(self, fold) -> dict:
        scalars, maps, declared = {}, {}, []
        for entry in self.layout.get("storage") or []:
            self.current_root = entry.get("label", "")
            type_doc = self.types.get(entry.get("type"), {})
            encoding = type_doc.get("encoding")
            label = entry.get("label", "")
            slot = int(entry.get("slot", 0))
            if encoding == "mapping":
                declared.append(label)
                self._paths = 0
                value, _ = self._read_mapping(slot, type_doc, fold, label)
                maps[label] = value
                continue
            # Top-level aggregates stay out of the scalar name/value diff and
            # are walked so every owned slot is attributed for coverage; the
            # mapping members they hold are flattened into name-keyed maps.
            if (type_doc.get("members") or encoding in ("dynamic_array", "bytes")
                    or self._array_length(type_doc) is not None):
                self._paths = 0
                value, _ = self.read_value(slot, entry.get("type"), fold, label)
                collect_aggregate_maps(self.types, entry.get("type"), value, label,
                                       maps, declared)
                continue
            value, _ = self._scalar(
                slot, type_doc, fold,
                offset=int(entry.get("offset", 0)), path=label)
            scalars[label] = value
        maps["__declared__"] = sorted(set(declared))
        return {"scalars": scalars, "maps": maps}


def canonical_raw_word(word: bytes, fold):
    """A raw slot word as both legs compare it: an address-shaped word folded to
    its symbol, anything else as an integer."""
    folded = fold("0x" + word[-20:].hex())
    return (folded if any(word) and not str(folded).startswith("?")
            else int.from_bytes(word, "big"))


def grouped_uncovered_slots(slots: Iterable[int], writes_by_slot: dict[int, list[int]],
                            calls: list[dict]) -> dict:
    """Group genuinely unresolved writes by physical class and call signature."""
    groups: dict[str, dict] = {}
    for slot in sorted(slots):
        group = "namespaced_or_assembly" if slot >= (1 << 128) else "unresolved_layout"
        item = groups.setdefault(group, {"slots": 0, "transactions": set(),
                                         "signatures": {}, "sample": []})
        item["slots"] += 1
        txns = writes_by_slot.get(slot) or []
        item["transactions"].update(txns)
        for txn in txns:
            sig = ((calls[txn].get("sig") if 0 <= txn < len(calls) else None)
                   or "<deployment/internal>")
            item["signatures"][sig] = item["signatures"].get(sig, 0) + 1
        if len(item["sample"]) < 12:
            item["sample"].append(str(slot))
    for item in groups.values():
        item["transactions"] = sorted(item["transactions"])
        item["signatures"] = dict(sorted(
            item["signatures"].items(), key=lambda pair: (-pair[1], pair[0])))
    return groups


def build_parameterized_getter_probes(abi: list[dict], calls: list[dict],
                                      fns: dict, max_per_method: int = 32,
                                      max_total: int = 4096) -> list[dict]:
    """Build ABI-driven read probes from argument tuples evidenced by replay.

    No function or contract names are recognised. Unary getters use the global
    pool for their exact ABI type. Multi-argument getters use tuples observed
    together in a transaction context, avoiding an unbounded global Cartesian
    product while preserving relationships such as ``(assetId, spoke)``.
    """
    contexts: list[tuple[int, dict[str, list[Any]]]] = []
    pools: dict[str, list[Any]] = {}
    pool_sources: dict[tuple[str, str], int] = {}
    # Dedup by a SET of keys, not a linear scan: `add` used to re-serialise
    # every value already in the pool on each insert, so a call carrying big
    # arrays (a uint256[8] proof plus a batch of identity commitments, which
    # `collect` recurses into element by element) made the probe builder
    # quadratic with a json.dumps per comparison — World ID's identity manager
    # hung there for over an hour. POOL_CAP then bounds the probe count itself:
    # past a few hundred distinct values per type the probes stop adding
    # information and just multiply replay time.
    seen_keys: dict[int, dict[str, set[str]]] = {}
    POOL_CAP = 256

    def add(dst: dict[str, list[Any]], typ: str, value: Any) -> None:
        vals = dst.setdefault(typ, [])
        keys = seen_keys.setdefault(id(dst), {}).setdefault(typ, set())
        key = _marker_key(value)
        if key in keys:
            return
        keys.add(key)
        if len(vals) < POOL_CAP:
            vals.append(value)

    def collect(dst: dict[str, list[Any]], value: Any, spec: dict) -> None:
        add(dst, canonical_abi_type(spec), value)
        elem = _array_element_spec(spec)
        if elem is not None:
            for item in value or []:
                collect(dst, item, elem)
        elif spec.get("type") == "tuple":
            for item, component in zip(value or [], spec.get("components") or []):
                collect(dst, item, component)

    for call_index, call in enumerate(calls or []):
        source = int(call.get("i", call_index))
        local: dict[str, list[Any]] = {}
        sender = call.get("sender")
        if isinstance(sender, dict) and set(sender) == {"__addr__"}:
            add(local, "address", sender)
        inputs = ((fns.get(call.get("sig")) or {}).get("inputs") or [])
        for value, spec in zip(call.get("args") or [], inputs):
            collect(local, value, spec)
        for typ, values in local.items():
            for value in values:
                add(pools, typ, value)
                pool_sources.setdefault((typ, _marker_key(value)), source)
        contexts.append((source, local))

    probes: list[dict] = []
    for entry in abi or []:
        inputs = entry.get("inputs") or []
        if (entry.get("type") != "function" or not inputs
                or not entry.get("outputs")
                or entry.get("stateMutability") not in ("view", "pure")):
            continue
        sig = entry["name"] + "(" + ",".join(
            canonical_abi_type(spec) for spec in inputs) + ")"
        types = [canonical_abi_type(spec) for spec in inputs]
        tuples: list[list[Any]] = []
        tuple_sources: dict[str, int] = {}

        def add_tuple(items: Iterable[Any], source: int | None = None) -> None:
            value = list(items)
            key = _marker_key(value)
            if len(tuples) < max_per_method and all(
                    _marker_key(old) != key for old in tuples):
                tuples.append(value)
                if source is not None:
                    tuple_sources[key] = source

        # Exact historical invocations are always the strongest evidence.
        for call in calls or []:
            if call.get("sig") == sig:
                add_tuple(call.get("args") or [], int(call.get("i", 0)))
        if len(types) == 1:
            values = list(pools.get(types[0], ()))
            if re.fullmatch(r"u?int\d*", types[0]):
                values.sort(key=lambda value: (
                    not (type(value) is int and -4096 <= value <= 4096),
                    abs(value) if type(value) is int else 0))
            for value in values:
                add_tuple([value], pool_sources.get((types[0], _marker_key(value))))
        else:
            for source, local in contexts:
                choices = [local.get(typ) or [] for typ in types]
                if all(choices):
                    for combination in itertools.product(*choices):
                        add_tuple(combination, source)
                        if len(tuples) >= max_per_method:
                            break
                if len(tuples) >= max_per_method:
                    break
        for args in tuples:
            probe = {"sig": sig, "args": args,
                     "outputs": entry.get("outputs") or []}
            source = tuple_sources.get(_marker_key(args))
            if source is not None:
                probe["source_txn"] = source
            probes.append(probe)
            if len(probes) >= max_total:
                return probes
    return probes
