// SPDX-License-Identifier: MIT
pragma solidity ^0.8.29;

// push() on an array of mappings returns the new element.
contract MappingArrayPush {
    mapping(uint => uint) zero;          // slot 0
    mapping(uint => uint)[] ma;          // slot 1
    function set() public {
        ma.push()[1] = 5;
        ma.push();
        ma[1][2] = 6;
        mapping(uint => uint) storage r = ma.push(); r[3] = 7;
    }
    function get(uint i) public view returns (uint, uint, uint, uint, uint, uint) {
        return (ma.length, ma[0][i], ma[1][2], ma[2][3], zero[1], zero[3]);
    }
}

library PointerLib {
    function add(uint[] storage r, uint v) internal { r.push(v); }
}

// Internal function pointers pass and return storage references.
contract StoragePointerCalls {
    uint[] xs; uint[] ys; uint[] zs;
    function add1(uint[] storage r, uint v) internal { r.push(v + 1); }
    function add2(uint[] storage r, uint v) internal { r.push(v + 2); }
    function pick(bool b) internal pure returns (function(uint[] storage, uint) internal f) { f = b ? add1 : add2; }
    function gx() internal view returns (uint[] storage) { return xs; }
    function gz() internal view returns (uint[] storage) { return zs; }
    function set() public {
        ys.push(100);
        pick(true)(xs, 10);
        pick(false)(ys, 10);
        function(uint[] storage, uint) internal lib = PointerLib.add;
        lib(ys, 5);
        function() internal view returns (uint[] storage) g = gx;
        g().push(2);
        g = gz;
        g().push(3);
    }
    function get(uint i) public view returns (uint, uint, uint, uint, uint) {
        return (xs.length, ys.length, ys[i], xs[1], zs[0]);
    }
}

// A slot between 2^16 and 2^64 has one view for typed and assembly access (SR1).
contract MidRegionRepoint layout at 100000 {
    struct S { uint a; uint b; }
    S s;
    function ptr() internal view returns (S storage p) { assembly { p.slot := s.slot } }
    function setViaPtr(uint v) external { ptr().b = v; }
    function setA(uint v) external { s.a = v; }
    function get() external view returns (uint, uint) { return (s.a, s.b); }
}

// selfdestruct pays out while the account holds storage boxes (SR4).
contract DestructWithStorage {
    uint x;
    mapping(uint => uint) m;
    function set() external { x = 1; m[5] = 6; }
    function kill(address payable to) external { selfdestruct(to); }
    function get() external view returns (uint, uint) { return (x, m[5]); }
}

// SR2: a constant sload/sstore inside a far (>= 2^64) object must address
// that object's word, not a box of its own.
contract FarConstantSlot layout at 0x100000000000000000000 {
    struct S { uint a; uint b; }
    S s;
    uint constant B = 0x100000000000000000001;
    function set(uint v) external { s.b = v; }
    function getAsm() external view returns (uint r) { assembly { r := sload(B) } }
    function setAsm(uint v) external { assembly { sstore(B, v) } }
    function getB() external view returns (uint) { return s.b; }
}

// SR3: an object of 2^64+ slots: element slots past 2^64 stay EVM slots.
contract HugeArray {
    struct T { uint x; }
    T[2**70] big;
    function slotOf() external view returns (uint r) { T storage p = big[2**64]; assembly { r := p.slot } }
    function set(uint v) external { big[2**64].x = v; }
    function getAsm() external view returns (uint r) { assembly { r := sload(0x10000000000000000) } }
}

// SR5: writing zero to storage that was never written allocates nothing.
contract ZeroWrites {
    mapping(uint => uint) m;
    uint x;
    function clear(uint k) external { delete m[k]; x = 0; }
    function set(uint k) external { m[k] = 1; x = 2; }
    function get(uint k) external view returns (uint, uint) { return (m[k], x); }
}
