// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// A memory `bytes` of a length around the AVM value cap (4,096 bytes), stored and read back.
/// The storage writer pads the last chunk and images a page at a time: neither intermediate
/// may exceed one AVM value while the payload itself fits in one, and a shorter store must
/// clear the data words the longer value leaves behind. A value above the cap is stored
/// through the arena copy; reading it back whole (keccak256 of it) is beyond one AVM value.
contract BytesValueCap {
    struct Holder {
        uint256 tag;
        bytes data;
    }

    bytes direct;
    Holder holder;

    function pattern(uint256 n) internal pure returns (bytes memory b) {
        b = new bytes(n);
        if (n == 0) return b;
        b[0] = 0x11;
        b[n / 2] = 0x33;
        b[n - 1] = 0x22;
    }

    /// The bytes at 0, n / 2 and n - 1 of the stored value, read one element at a time.
    function probes(bytes storage b) internal view returns (bytes3) {
        uint256 n = b.length;
        if (n == 0) return 0;
        return bytes3(abi.encodePacked(b[0], b[n / 2], b[n - 1]));
    }

    /// Data word `i` of the long form, at keccak256(slot) + i as solc lays it out.
    function words(bytes storage b, uint256[] calldata indexes) internal view returns (bytes32[] memory r) {
        uint256 slot;
        assembly {
            slot := b.slot
        }
        uint256 base = uint256(keccak256(abi.encode(slot)));
        r = new bytes32[](indexes.length);
        for (uint256 k = 0; k < indexes.length; k++) {
            uint256 word = base + indexes[k];
            bytes32 value;
            assembly {
                value := sload(word)
            }
            r[k] = value;
        }
    }

    function storeDirect(uint256 n) external returns (uint256, bytes3) {
        direct = pattern(n);
        return (direct.length, probes(direct));
    }

    function storeMember(uint256 n) external returns (uint256, bytes3) {
        holder.data = pattern(n);
        return (holder.data.length, probes(holder.data));
    }

    function digestDirect() external view returns (bytes32) {
        return keccak256(direct);
    }

    function digestMember() external view returns (bytes32) {
        return keccak256(holder.data);
    }

    function wordsDirect(uint256[] calldata indexes) external view returns (bytes32[] memory) {
        return words(direct, indexes);
    }

    function wordsMember(uint256[] calldata indexes) external view returns (bytes32[] memory) {
        return words(holder.data, indexes);
    }
}
