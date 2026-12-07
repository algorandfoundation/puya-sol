// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// --storage-hash sha256: every slot derivation (mapping entries, array and
// bytes data) hashes with sha256; values behave as with keccak slots.
contract Sha256Storage {
    struct Pos { uint128 a; uint128 b; uint256 c; }
    mapping(address => uint256) public balances;
    mapping(address => mapping(address => uint256)) public allowances;
    uint256[] public items;
    string public name;
    mapping(uint256 => Pos) public positions;
    bytes public blob;

    function set(address who) external {
        balances[who] = 7;
        allowances[who][address(this)] = 9;
        items.push(11);
        items.push(12);
        name = "a string long enough to use the long form of storage";
        positions[3] = Pos(1, 2, 3);
        for (uint8 i = 0; i < 40; i++) blob.push(bytes1(i));
        blob.pop();
    }

    function get(address who) external view returns (uint256, uint256, uint256, uint256, uint256, uint256, uint256, uint8) {
        Pos memory p = positions[3];
        return (balances[who], allowances[who][address(this)], items[1], bytes(name).length,
            p.a + p.b, p.c, blob.length, uint8(blob[38]));
    }
}
