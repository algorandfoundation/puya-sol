// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// The value a library function is called on (`x.f(args)`) when it is a storage reference and the function's first
/// parameter is in memory. A public library function is reached by DELEGATECALL: solc evaluates the callee, and
/// with it the value, before the arguments on both pipelines, and copies it there. An internal one follows the
/// pipeline's own order.
library Records {
    struct In { uint256 x; uint256 y; }
    struct Outer { uint256 pad; In inner; }

    function readX(In memory self, uint256 n) public pure returns (uint256) { return self.x * 10 + n; }
    function len(uint256[] memory self, uint256 n) public pure returns (uint256) { return self.length * 10 + n; }
    function first(uint256[] memory self, uint256 n) public pure returns (uint256) { return self[0] * 10 + n; }
    function size(bytes memory self, uint256 n) public pure returns (uint256) { return self.length * 10 + n; }
    function word(string memory self, uint256 n) public pure returns (uint256) { return bytes(self).length * 10 + n; }
    function tag(uint256 self, uint256 n) public pure returns (uint256) { return self * 10 + n; }
    function live(In storage self, uint256 n) public view returns (uint256) { return self.x * 10 + n; }
    function readXExternal(In memory self, uint256 n) external pure returns (uint256) { return self.x * 10 + n; }
    function lenExternal(uint256[] memory self, uint256 n) external pure returns (uint256) { return self.length * 10 + n; }

    function readXInternal(In memory self, uint256 n) internal pure returns (uint256) { return self.x * 10 + n; }
    function lenInternal(uint256[] memory self, uint256 n) internal pure returns (uint256) { return self.length * 10 + n; }
    function tagInternal(uint256 self, uint256 n) internal pure returns (uint256) { return self * 10 + n; }
}

contract BoundLibraryReceiver {
    using Records for Records.In;
    using Records for uint256[];
    using Records for bytes;
    using Records for string;
    using Records for uint256;

    Records.In inn;
    Records.In other;
    uint256[] arr;
    bytes bs;
    string str;
    mapping(uint256 => uint256[]) m;
    uint256 c;

    function reset() internal {
        delete arr; arr.push(1);
        inn = Records.In(1, 2); other = Records.In(3, 4);
        bs = hex"0102"; str = "ab";
        delete m[1]; delete m[2]; m[1].push(4); m[2].push(5); m[2].push(6);
        c = 0;
    }
    function grow() internal returns (uint256) { arr.push(7); return 1; }
    function setInn() internal returns (uint256) { inn.x = 50; return 1; }
    function setBs() internal returns (uint256) { bs.push(0x03); return 1; }
    function setStr() internal returns (uint256) { str = "abcdef"; return 1; }
    function next() internal returns (uint256) { return ++c; }
    function poke(uint256[] memory a) internal pure returns (uint256) { a[0] = 9; return 1; }

    // A public library function called on the value.
    function structReceiver() external returns (uint256) { reset(); return inn.readX(setInn()); }
    function arrayReceiver() external returns (uint256) { reset(); return arr.len(grow()); }
    function bytesReceiver() external returns (uint256) { reset(); return bs.size(setBs()); }
    function stringReceiver() external returns (uint256) { reset(); return str.word(setStr()); }
    function mappingReceiver() external returns (uint256) { reset(); uint256 k = 1; return m[k].len(k = 2); }
    function pointerReceiver() external returns (uint256) {
        reset(); Records.In storage p = inn; return p.readX(setInn());
    }
    function conditionalReceiver(bool pick) external returns (uint256) {
        reset(); return (pick ? inn : other).readX(setInn());
    }
    function order() external returns (uint256) { reset(); return next().tag(next()); }
    /// A storage parameter is the slot: the function reads what the argument wrote.
    function storageSelf() external returns (uint256) { reset(); return inn.live(setInn()); }
    /// A memory value is encoded once every argument ran.
    function memoryReceiver() external returns (uint256) {
        reset(); uint256[] memory a = new uint256[](1); a[0] = 3; return a.first(poke(a));
    }

    // The same functions called by name: every argument is encoded once all of them ran.
    function structArgument() external returns (uint256) { reset(); return Records.readX(inn, setInn()); }
    function arrayArgument() external returns (uint256) { reset(); return Records.len(arr, grow()); }

    // Internal library functions called on the value.
    function structReceiverInternal() external returns (uint256) { reset(); return inn.readXInternal(setInn()); }
    function arrayReceiverInternal() external returns (uint256) { reset(); return arr.lenInternal(grow()); }
    function orderInternal() external returns (uint256) { reset(); return next().tagInternal(next()); }
}

/// More forms of the value: a function's storage result, an array element, a nested member, and library functions
/// declared external.
contract ReceiverForms {
    using Records for Records.In;
    using Records for uint256[];

    Records.In inn;
    Records.In[] items;
    Records.Outer outer;
    uint256[] arr;
    uint256[][] nested;
    uint256 c;

    function reset() internal {
        inn = Records.In(1, 2);
        delete items; items.push(Records.In(1, 2)); items.push(Records.In(3, 4));
        outer = Records.Outer(0, Records.In(1, 2));
        delete arr; arr.push(1);
        delete nested; nested.push(); nested.push(); nested[0].push(4); nested[1].push(5); nested[1].push(6);
        c = 0;
    }
    function setInn() internal returns (uint256) { inn.x = 50; return 1; }
    function setItem() internal returns (uint256) { items[0].x = 50; return 1; }
    function setOuter() internal returns (uint256) { outer.inner.x = 50; return 1; }
    function grow() internal returns (uint256) { arr.push(7); return 1; }
    function get() internal view returns (Records.In storage) { return inn; }
    function getCounting() internal returns (Records.In storage) { c += 1; return inn; }
    function next() internal returns (uint256) { return ++c; }

    function resultReceiver() external returns (uint256) { reset(); return get().readX(setInn()); }
    function resultOrder() external returns (uint256) { reset(); return getCounting().readX(next()); }
    function elementReceiver() external returns (uint256) { reset(); return items[0].readX(setItem()); }
    function elementDesignator() external returns (uint256) { reset(); uint256 i = 0; return items[i].readX(i = 1); }
    function memberReceiver() external returns (uint256) { reset(); return outer.inner.readX(setOuter()); }
    function nestedDesignator() external returns (uint256) { reset(); uint256 i = 0; return nested[i].len(i = 1); }
    function externalStruct() external returns (uint256) { reset(); return inn.readXExternal(setInn()); }
    function externalArray() external returns (uint256) { reset(); return arr.lenExternal(grow()); }
}
