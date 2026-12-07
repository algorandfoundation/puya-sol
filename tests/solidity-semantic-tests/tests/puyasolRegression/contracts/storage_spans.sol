// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

/// Storage objects whose words move as spans: bytes data (declared and mapping-held, across page boundaries,
/// grown, shrunk, cleared), a dynamic array of structs with a bytes member, two-word and gapped structs in
/// mappings, and a struct holding a dynamic array between two words.
contract StorageSpans {
    struct Action { int256 parent; address target; bytes data; }
    struct P { uint256 a; uint256 b; }
    struct G { uint256 a; bytes s; uint256 b; }
    struct H { uint256 a; uint256[] arr; uint256 b; }

    bytes internal blob;                       // slot 0, data at keccak(0)
    mapping(uint256 => bytes) internal blobs;  // slot 1
    Action[] internal actions;                 // slot 2
    mapping(uint256 => P) internal ps;         // slot 3
    mapping(uint256 => G) internal gs;         // slot 4
    H internal h;                              // slots 5..7

    /// n bytes: the words seed * 1000003 + 7 * i (i the byte offset of the word), the last one cut.
    function _pattern(uint256 n, uint256 seed) internal pure returns (bytes memory b) {
        b = new bytes(n);
        for (uint256 i = 0; i < n; i += 32) {
            bytes32 w = bytes32(seed * 1000003 + 7 * i);
            assembly { mstore(add(add(b, 32), i), w) }
        }
    }

    function _hash(bytes memory b) internal pure returns (uint256) { return uint256(keccak256(b)); }

    function setBlob(uint256 n, uint256 seed) external { blob = _pattern(n, seed); }
    function blobLen() external view returns (uint256) { return blob.length; }
    function blobHash() external view returns (uint256) { return _hash(blob); }
    function blobByte(uint256 i) external view returns (uint256) { return uint8(blob[i]); }

    function setBlobs(uint256 k, uint256 n, uint256 seed) external { blobs[k] = _pattern(n, seed); }
    function blobsLen(uint256 k) external view returns (uint256) { return blobs[k].length; }
    function blobsHash(uint256 k) external view returns (uint256) { return _hash(blobs[k]); }

    function push(int256 parent, address target, uint256 n, uint256 seed) external {
        actions.push(Action(parent, target, _pattern(n, seed)));
    }
    function read(uint256 k) external view returns (int256, address, uint256, uint256) {
        Action memory a = actions[k];
        return (a.parent, a.target, a.data.length, _hash(a.data));
    }
    function clear() external { delete actions; }
    function count() external view returns (uint256) { return actions.length; }

    function setP(uint256 k, uint256 a, uint256 b) external { ps[k] = P(a, b); }
    function getP(uint256 k) external view returns (uint256, uint256) { P memory p = ps[k]; return (p.a, p.b); }
    function delP(uint256 k) external { delete ps[k]; }

    function setG(uint256 k, uint256 a, uint256 n, uint256 seed, uint256 b) external { gs[k] = G(a, _pattern(n, seed), b); }
    function getG(uint256 k) external view returns (uint256, uint256, uint256, uint256) {
        G memory g = gs[k];
        return (g.a, g.s.length, _hash(g.s), g.b);
    }
    function delG(uint256 k) external { delete gs[k]; }

    function setH(uint256 a, uint256 n, uint256 b) external {
        h.a = a;
        delete h.arr;
        for (uint256 i = 0; i < n; i++) h.arr.push(i + 1);
        h.b = b;
    }
    function getH() external view returns (uint256, uint256, uint256, uint256) {
        H memory x = h;
        uint256 s = 0;
        for (uint256 i = 0; i < x.arr.length; i++) s += x.arr[i];
        return (x.a, x.arr.length, s, x.b);
    }
}
