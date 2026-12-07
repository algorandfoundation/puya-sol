// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Typed reads of memory words an assembly block dirtied; arrays and bytes that cross 4,096-byte boundaries after an
// odd free-pointer offset; structs with nested dynamic members and aliases; zero-length allocations and default
// values.
contract TypedMemoryReadsAtPageEnds {
    enum Color { Red, Green, Blue }
    struct In { uint16 a; int8 b; }
    struct Out { bytes name; uint8[] list; In inner; In[2] pair; string[] tags; }

    function dirty() external pure returns (uint8 a, int8 b, bool c, bytes3 d, address e, uint256 f) {
        uint8[1] memory ua; int8[1] memory ia; bool[1] memory ba; bytes3[1] memory fa; address[1] memory aa;
        assembly { mstore(ua, 0x1ff) mstore(ia, 0x180) mstore(ba, 0x100) mstore(fa, not(0)) mstore(aa, not(0)) }
        a = ua[0]; b = ia[0]; c = ba[0]; d = fa[0]; e = aa[0];
        f = uint256(ua[0]) + 1;
    }
    function dirtyEnum(uint256 v) external pure returns (Color k) {
        Color[1] memory ka;
        assembly { mstore(ka, v) }
        k = ka[0];
    }
    function seam(uint256 skew, uint256 n, uint256 i, uint256 v) external pure returns (uint256 r0, uint256 r1, uint256 r2, bytes32 h) {
        assembly { mstore(0x40, add(mload(0x40), skew)) }
        uint256[] memory a = new uint256[](n);
        a[i] = v; a[i + 1] = ~v;
        r0 = a[i - 1]; r1 = a[i]; r2 = a[i + 1];
        h = keccak256(abi.encode(a[i - 1], a[i], a[i + 1]));
    }
    function seamBytes(uint256 skew, uint256 n, uint256 i) external pure returns (bytes1 x, bytes1 y, uint256 len, bytes32 h) {
        assembly { mstore(0x40, add(mload(0x40), skew)) }
        bytes memory b = new bytes(n);
        b[i] = 0xaa; b[i + 1] = 0xbb;
        x = b[i]; y = b[i + 1]; len = b.length;
        h = keccak256(b);
    }
    function structs(uint8 x, string memory s) external pure returns (bytes memory) {
        Out memory o;
        o.name = bytes(s);
        o.list = new uint8[](3); o.list[1] = x;
        o.inner = In(65535, -1);
        o.pair[1].b = -128;
        o.tags = new string[](2); o.tags[1] = s;
        Out memory alias_ = o;
        alias_.inner.a = 7;
        assembly { let p := mload(0x40) }
        return abi.encode(o);
    }
    function empties() external pure returns (bytes memory) {
        uint256[] memory a = new uint256[](0); bytes memory b = new bytes(0); string[] memory c = new string[](0); In[] memory d = new In[](0);
        assembly { let p := mload(0x40) }
        return abi.encode(a, b, c, d, a.length + b.length + c.length + d.length);
    }
    function defaults() external pure returns (bytes memory) {
        Out memory o; Out[2] memory arr;
        assembly { let p := mload(0x40) }
        return abi.encode(o, arr[1].pair[0].a, arr[0].tags.length, arr[1].name.length);
    }
    function structSeam(uint256 skew, uint256 n) external pure returns (uint16 a, int8 b, bytes memory e) {
        assembly { mstore(0x40, add(mload(0x40), skew)) }
        new uint256[](n);
        In memory x = In(513, -3);
        In[] memory xs = new In[](2);
        xs[1] = x;
        a = xs[1].a; b = xs[1].b;
        e = abi.encode(xs);
    }
}
