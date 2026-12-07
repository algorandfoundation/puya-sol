// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// `b[i]` of a bytesN held in storage reads a byte of the loaded value; it is not a
// storage element (AnimeMetaverse `merkleRoot[0] != 0`, GenArt721's hex table).
contract StorageBytesNIndex {
    struct Tagged { bytes4 tag; uint256 n; }

    bytes32 public root;
    bytes16 private _HEX_SYMBOLS = "0123456789abcdef";
    Tagged private tagged;
    mapping(uint256 => bytes8) private codes;

    function setRoot(bytes32 r) external { root = r; }
    function setTag(bytes4 t) external { tagged = Tagged(t, 1); }
    function setCode(uint256 k, bytes8 c) external { codes[k] = c; }

    function rootSet() external view returns (bool) {
        require(root[0] != 0, "root not set");
        return true;
    }

    function rootByte(uint256 i) external view returns (bytes1) { return root[i]; }
    function tagByte(uint256 i) external view returns (bytes1) { return tagged.tag[i]; }
    function codeByte(uint256 k, uint256 i) external view returns (bytes1) { return codes[k][i]; }

    function toHex(uint256 value, uint256 length) external view returns (string memory) {
        bytes memory buffer = new bytes(2 * length + 2);
        buffer[0] = "0";
        buffer[1] = "x";
        for (uint256 i = 2 * length + 1; i > 1; --i) {
            buffer[i] = _HEX_SYMBOLS[value & 0xf];
            value >>= 4;
        }
        return string(buffer);
    }
}
