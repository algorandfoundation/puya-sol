// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// mapping keys convert to the key type before hashing (solc).
contract MappingKeyConversion {
    mapping(bytes4 => bool) supported;
    mapping(bytes32 => uint) roles;
    mapping(int256 => uint) signedKeys;
    constructor() { supported[0x01ffc9a7] = true; roles["ADMIN"] = 7; }
    function supportsInterface(bytes4 id) external view returns (bool) { return supported[id]; }
    function role(bytes32 name) external view returns (uint) { return roles[name]; }
    function setNarrow(int8 k) external { signedKeys[k] = 1; }
    function getWide(int256 k) external view returns (uint) { return signedKeys[k]; }
}

// RT1: constant assembly slots inside a dynamic array's data or a mapping value.
contract ConstantSlotInsideArray {
    uint256[] arr;                       // slot 0
    struct P { uint256 x; uint256 y; }
    mapping(uint => P) m;                // slot 1
    uint256 constant ARR1 = 0x290decd9548b62a8d60345a988386fc84ba6bc95484008f6362f93160ef3e564;
    function fill() external { arr.push(11); arr.push(22); arr.push(33); m[5] = P(44, 55); }
    function rd() external view returns (uint a0, uint a1, uint my) {
        assembly {
            a0 := sload(0x290decd9548b62a8d60345a988386fc84ba6bc95484008f6362f93160ef3e563)
            a1 := sload(ARR1)
            my := sload(0xe2689cd4a84e23ad2f564004f1c9013e9589d260bde6380aba3ca7e09e4df40d)
        }
    }
    function wr() external { assembly { sstore(ARR1, 99) } }
    function typed() external view returns (uint, uint) { return (arr[1], m[5].y); }
}

// RT1: a `.slot :=` constant inside a dynamic array's data.
contract RepointInsideArray {
    uint256[] arr;
    function fill() external { arr.push(11); arr.push(22); arr.push(33); }
    function tail() internal pure returns (uint256[2] storage t) {
        assembly { t.slot := 0x290decd9548b62a8d60345a988386fc84ba6bc95484008f6362f93160ef3e564 }
    }
    function rd() external view returns (uint, uint) { uint256[2] storage t = tail(); return (t[0], t[1]); }
    function wr() external { tail()[1] = 77; }
    function typed() external view returns (uint) { return arr[2]; }
}

// RT2: a re-pointed object that straddles slot 2^64.
contract RepointStraddles {
    struct S { uint256 a; uint256 b; }
    uint256 x;
    function ptr() internal pure returns (S storage p) { assembly { p.slot := 0xffffffffffffffff } }
    function w(uint v) external { S storage p = ptr(); p.a = v; p.b = v + 1; }
    function r() external view returns (uint lo, uint hi, uint b) {
        S storage p = ptr();
        assembly { lo := sload(0xffffffffffffffff) hi := sload(0x10000000000000000) }
        b = p.b;
    }
    function wAsm(uint v) external { assembly { sstore(0x10000000000000000, v) } }
}

// RT3: an all-zero struct written as a span allocates nothing.
contract ZeroSpan {
    struct S { uint256 a; uint256 b; uint256 c; }
    mapping(uint => S) m;
    function zeroAssign(uint k) external { m[k] = S(0, 0, 0); }
    function get(uint k) external view returns (uint, uint, uint) { S memory s = m[k]; return (s.a, s.b, s.c); }
}

// RT4: a forged array length lets element offsets pass 2^64; `.slot` stays the EVM slot.
contract ForgedLength {
    struct Big { uint256[4096] x; }
    Big[] arr;
    function forge() external { assembly { sstore(arr.slot, 0x20000000000000) } }
    function w(uint i, uint v) external { arr[i].x[3] = v; }
    function r(uint i) external view returns (uint) { return arr[i].x[3]; }
    function slotOf(uint i) external view returns (uint s) { Big storage p = arr[i]; assembly { s := p.slot } }
}


// OZ StorageSlot-style helpers (a storage pointer's `.slot`, a slot passed as a
// constant argument) and Permit2-style `sstore(p.slot, w)` keep anchor boxes.
library StorageSlotLike {
    struct AddressSlot { address value; }
    struct StringSlot { string value; }
    function getAddressSlot(bytes32 slot) internal pure returns (AddressSlot storage r) { assembly { r.slot := slot } }
    function getStringSlot(string storage store) internal pure returns (StringSlot storage r) { assembly { r.slot := store.slot } }
}

contract SlotPatterns {
    bytes32 internal constant IMPL = bytes32(uint256(keccak256("eip1967.proxy.implementation")) - 1);
    struct Packed { uint128 amount; uint64 expiry; uint64 nonce; }
    mapping(address => mapping(uint => Packed)) allowed;
    mapping(address => uint) balances;
    string name;
    uint[] items;

    function setImpl(address a) external { StorageSlotLike.getAddressSlot(IMPL).value = a; }
    function impl() external view returns (address a) { a = StorageSlotLike.getAddressSlot(IMPL).value; }
    function setName(string calldata n) external { StorageSlotLike.getStringSlot(name).value = n; }
    function getName() external view returns (string memory) { return name; }
    function setPacked(address o, uint k, uint128 a, uint64 e) external {
        Packed storage p = allowed[o][k];
        uint256 word = uint256(a) | (uint256(e) << 128) | (uint256(7) << 192);
        assembly { sstore(p.slot, word) }
    }
    function getPacked(address o, uint k) external view returns (uint128, uint64, uint64) {
        Packed storage p = allowed[o][k]; return (p.amount, p.expiry, p.nonce);
    }
    function bump(address o, uint k) external { Packed storage p = allowed[o][k]; uint w; assembly { w := sload(p.slot) } p.nonce += 1; }
    function add(address a, uint v) external { balances[a] += v; items.push(v); }
    function get(address a) external view returns (uint, uint) { return (balances[a], items.length); }
}
