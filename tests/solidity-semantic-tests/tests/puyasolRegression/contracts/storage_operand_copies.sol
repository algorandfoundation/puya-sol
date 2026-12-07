// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A storage reference names its slot where it is evaluated. Its contents are copied to memory where solc's code
// generator converts the operand, and that can be after the other operands of the construct ran. Every function
// here has a storage operand beside an operand that writes that storage or changes what the operand names.

/// A struct constructor's storage argument beside an argument that writes that storage: legacy solc copies it where
/// it is evaluated, via-IR after every argument ran.
contract StructArguments {
    struct St { uint256[] a; uint256 b; }
    struct Keep { uint256[] p; uint256[] a; uint256 b; }
    struct Two { uint256[] a; uint256[] c; uint256 b; }
    struct In { uint256 x; uint256 y; }
    struct Out { In i; uint256 b; }
    struct WithBytes { bytes s; uint256 b; }
    struct Fixed { uint256[3] f; uint256 b; }
    struct Wrap { St s; uint256 n; }

    uint256[] arr;
    uint256[] arr2;
    In inn;
    bytes bs;
    uint256[3] fixedArr;
    mapping(uint256 => uint256[]) m;
    uint256 k;

    function reset() internal {
        delete arr; arr.push(1);
        delete arr2; arr2.push(5);
        inn = In(1, 2);
        bs = hex"0102";
        fixedArr = [uint256(1), 2, 3];
        delete m[0]; delete m[1];
        m[0].push(10);
        m[1].push(20); m[1].push(21);
        k = 0;
    }
    function grow() internal returns (uint256) { arr.push(7); return 1; }
    function growBoth() internal returns (uint256) { arr.push(7); arr2.push(8); arr2.push(9); return 1; }
    function setInn() internal returns (uint256) { inn.x = 50; return 1; }
    function setBs() internal returns (uint256) { bs.push(0x03); bs[0] = 0x09; return 1; }
    function setFixed() internal returns (uint256) { fixedArr[1] = 70; return 1; }
    function bump() internal returns (uint256) { k = 1; m[0].push(11); return 1; }

    function arrayFirst() external returns (uint256) { reset(); St memory s = St(arr, grow()); return s.a.length; }
    function arrayLast() external returns (uint256) { reset(); St memory s = St({b: grow(), a: arr}); return s.a.length; }
    function named() external returns (uint256) { reset(); St memory s = St({a: arr, b: grow()}); return s.a.length; }
    function two() external returns (uint256) {
        reset(); Two memory t = Two(arr, arr2, growBoth()); return t.a.length * 10 + t.c.length;
    }
    function between() external returns (uint256) {
        reset(); Two memory t = Two({a: arr, b: growBoth(), c: arr2}); return t.a.length * 10 + t.c.length;
    }
    function structFirst() external returns (uint256) { reset(); Out memory o = Out(inn, setInn()); return o.i.x; }
    function bytesFirst() external returns (uint256) {
        reset(); WithBytes memory w = WithBytes(bs, setBs()); return uint256(uint8(w.s[0])) * 16 + w.s.length;
    }
    function fixedFirst() external returns (uint256) { reset(); Fixed memory f = Fixed(fixedArr, setFixed()); return f.f[1]; }
    /// The slot is the one the argument named when it ran; its contents are read after every argument.
    function designator() external returns (uint256) {
        reset(); St memory s = St(m[k], bump()); return s.a.length * 100 + s.a[0];
    }
    function pointer() external returns (uint256) {
        reset(); uint256[] storage p = arr; St memory s = St(p, grow()); return s.a.length;
    }
    function conditional(bool c) external returns (uint256) {
        reset(); St memory s = St(c ? arr : arr2, growBoth()); return s.a.length;
    }
    function nested() external returns (uint256) {
        reset(); Wrap memory w = Wrap(St(arr, grow()), 3); return w.s.a.length * 10 + w.n;
    }
    function made() internal returns (St memory) { return St(arr, grow()); }
    function returned() external returns (uint256) { reset(); return made().a.length; }
    function length_() external returns (uint256) { reset(); return St(arr, grow()).a.length; }
    function argument() external returns (uint256) { reset(); return count(St(arr, grow())); }
    function count(St memory s) internal pure returns (uint256) { return s.a.length; }
    /// The struct keeps a memory argument, so it is built in memory in every build.
    function keeps() external returns (uint256) {
        reset();
        uint256[] memory x = new uint256[](2);
        Keep memory h = Keep(x, arr, grow());
        x[0] = 4;
        return h.a.length * 10 + h.p[0];
    }
    /// Assembly that reads a memory object of this function: its objects live in memory in every build.
    function withAssembly() external returns (uint256 r) {
        reset();
        St memory s = St(arr, grow());
        uint256[] memory t = s.a;
        assembly { r := mload(t) }
    }
    /// The copy is the struct's own: a later write to storage does not reach it, and a write to it stays in memory.
    function independent() external returns (uint256) {
        reset(); St memory s = St(arr, grow()); arr.push(3); s.a[0] = 40; return s.a.length * 1000 + s.a[0] * 10 + arr[0];
    }
}

library Lengths {
    function lenL(uint256[] memory a, uint256) internal pure returns (uint256) { return a.length; }
}

/// Other constructs whose operands via-IR solc converts after all of them ran: a storage operand beside an operand
/// that writes that storage.
contract OtherOperands {
    using Lengths for uint256[];
    struct St { uint256[] a; uint256 b; }

    uint256[] arr;
    uint256[] arr2;
    bytes bs;
    mapping(uint256 => uint256[]) m;
    uint256 k;
    uint256 seen;

    function reset() internal {
        delete arr; arr.push(1);
        delete arr2; arr2.push(5);
        bs = hex"0102";
        delete m[0]; delete m[1];
        m[0].push(10);
        m[1].push(20); m[1].push(21);
        k = 0;
    }
    function grow() internal returns (uint256) { arr.push(7); return 1; }
    function growBoth() internal returns (uint256) { arr.push(7); arr2.push(8); arr2.push(9); return 1; }
    function bump() internal returns (uint256) { k = 1; m[0].push(11); return 1; }
    function growArr() internal returns (uint256[] memory r) { arr.push(7); r = new uint256[](3); }
    function setBs() internal returns (bytes memory) { bs.push(0x03); return hex"aa"; }

    function len(uint256[] memory a, uint256) internal pure returns (uint256) { return a.length; }
    function lenFirst(uint256[] memory a, uint256) internal pure returns (uint256) { return a.length * 100 + a[0]; }
    function lenW(uint256[] memory a, uint256) internal pure returns (uint256) { a[0] = 9; return a.length * 10 + a[0]; }
    function ext(uint256[] calldata a, uint256) external pure returns (uint256) { return a.length; }

    function call_() external returns (uint256) { reset(); return len(arr, grow()); }
    function callDesignator() external returns (uint256) { reset(); return lenFirst(m[k], bump()); }
    function callConditional(bool c) external returns (uint256) { reset(); return len(c ? arr : arr2, growBoth()); }
    function callWritten() external returns (uint256) { reset(); return lenW(arr, grow()); }
    function bound() external returns (uint256) { reset(); return arr.lenL(grow()); }
    function tupleDecl() external returns (uint256) {
        reset(); (uint256[] memory a, uint256 b) = (arr, grow()); return a.length * 10 + b;
    }
    function tupleAssign() external returns (uint256) {
        reset(); uint256[] memory a; uint256 b; (a, b) = (arr, grow()); return a.length * 10 + b;
    }
    function tupleDesignator() external returns (uint256) {
        reset(); (uint256[] memory a, uint256 b) = (m[k], bump()); return a.length * 100 + a[0] + b * 1000;
    }
    function ret() external returns (uint256[] memory, uint256) { reset(); return (arr, grow()); }
    function retDesignator() external returns (uint256[] memory, uint256) { reset(); return (m[k], bump()); }
    function retConditional(bool c) external returns (uint256[] memory, uint256) {
        reset(); return (c ? arr : arr2, growBoth());
    }
    function encoded() external returns (bytes memory) { reset(); return abi.encode(arr, grow()); }
    function encodedDesignator() external returns (bytes memory) { reset(); return abi.encode(m[k], bump()); }
    function encodedConditional(bool c) external returns (bytes memory) {
        reset(); return abi.encode(c ? arr : arr2, growBoth());
    }
    function packed() external returns (bytes memory) { reset(); return abi.encodePacked(arr, grow()); }
    function external_() external returns (uint256) { reset(); return this.ext(arr, grow()); }
    modifier fresh() { reset(); _; }
    modifier check(uint256[] memory a, uint256) { seen = a.length; _; }
    function modified() external fresh check(arr, grow()) returns (uint256) { return seen; }
    function concat() external returns (bytes memory) { reset(); return bytes.concat(bs, setBs()); }
    function inlineArray() external returns (uint256) {
        reset(); uint256[][2] memory p = [arr, growArr()]; return p[0].length * 10 + p[1].length;
    }
    function elementStore() external returns (uint256) {
        reset(); uint256[][] memory aa = new uint256[][](2); aa[grow()] = arr; return aa[1].length;
    }
    function memberStore() external returns (uint256) {
        reset(); St memory s; (s.a, s.b) = (arr, grow()); return s.a.length * 10 + s.b;
    }
}

/// An assignment whose source is a storage reference and whose target's index writes that storage.
contract AssignmentSources {
    struct In { uint256 x; uint256 y; }

    uint256[] arr;
    uint256[][] nested;
    mapping(uint256 => uint256[]) m;
    In inn;
    In[] ins;
    bytes bs;
    bytes[] bss;

    function reset() internal {
        delete arr; arr.push(1);
        delete nested; nested.push(); nested.push();
        delete m[1];
        inn = In(1, 2);
        delete ins; ins.push(); ins.push();
        bs = hex"0102";
        delete bss; bss.push(); bss.push();
    }
    function grow() internal returns (uint256) { arr.push(7); return 1; }
    function setInn() internal returns (uint256) { inn.x = 50; return 1; }
    function setBs() internal returns (uint256) { bs.push(0x03); return 1; }

    function storageArray() external returns (uint256) { reset(); nested[grow()] = arr; return nested[1].length; }
    function storageMapping() external returns (uint256) { reset(); m[grow()] = arr; return m[1].length; }
    function storageStruct() external returns (uint256) { reset(); ins[setInn()] = inn; return ins[1].x; }
    function storageBytes() external returns (uint256) { reset(); bss[setBs()] = bs; return bss[1].length; }
    function memoryArray() external returns (uint256) {
        reset(); uint256[][] memory aa = new uint256[][](2); aa[grow()] = arr; return aa[1].length;
    }
    function memoryStruct() external returns (uint256) {
        reset(); In[] memory mi = new In[](2); mi[setInn()] = inn; return mi[1].x;
    }
    function memoryBytes() external returns (uint256) {
        reset(); bytes[] memory mb = new bytes[](2); mb[setBs()] = bs; return mb[1].length;
    }
    function memoryLocal() external returns (uint256) {
        reset(); uint256[] memory a; uint256 n; (n, a) = (grow(), arr); return a.length * 10 + n;
    }
    /// The source's slot is the one it named before the target's index ran.
    function designator() external returns (uint256) {
        reset(); m[1].push(4); m[1].push(5); uint256[][] memory aa = new uint256[][](2);
        uint256 k = 0;
        aa[k = 1] = m[k];
        return aa[1].length;
    }
}
