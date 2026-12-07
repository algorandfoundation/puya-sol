// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// Yul `sstore`/`sload` on a box-held struct's `.slot` go through the named
/// dispatcher's slot word codec: every field type it packs (addresses, bytesN,
/// signed integers, enums, bools) round-trips through the EVM word.
contract BoxStructSlotCodec {
    enum Kind { None, Small, Large }
    struct W { address owner; bytes4 tag; int16 delta; bool flag; Kind kind; }
    mapping(uint256 => W) ws;

    function put(uint256 k, uint256 word)
        external returns (uint256 back, address owner, bytes4 tag, int16 delta, bool flag, Kind kind)
    {
        W storage w = ws[k];
        assembly { sstore(w.slot, word) }
        assembly { back := sload(w.slot) }
        (owner, tag, delta, flag, kind) = (w.owner, w.tag, w.delta, w.flag, w.kind);
    }

    function setThenLoad(uint256 k) external returns (uint256 back) {
        ws[k] = W(address(0x1234), 0xdeadbeef, -5, true, Kind.Large);
        W storage w = ws[k];
        assembly { back := sload(w.slot) }
    }
}
