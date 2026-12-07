// SPDX-License-Identifier: MIT
pragma solidity ^0.8.22;

// Struct constructors with storage arguments, calldata slice locals, new arrays of bool, int8, string, bytes and
// function pointers, large allocations, keccak256, sha256 and ecrecover (valid signature, bad v, zero r), meta types.
interface AI { function f(uint256 a, string calldata b) external returns (bool); }
interface MI { function a() external; function b(uint256) external returns (uint256); }
contract StructConstructionAndBuiltinCalls {
    struct T { uint256 a; uint256[2] b; }
    struct S { uint256 x; T t; uint256[] d; string s; bytes b; }
    S st; S[] arr; mapping(uint256 => S) m;
    function sc01(uint256 k) external returns (uint256 r, string memory o) {
        uint256[] memory d = new uint256[](2); d[1] = k;
        S memory s = S(1, T(2, [uint256(3), 4]), d, "str", hex"0102");
        st = s; arr.push(s);
        m[k] = S({s: "named", b: "", d: new uint256[](1), t: T({b: [k, k], a: 9}), x: 7});
        S memory c = st; S storage p = arr[0];
        r = c.x + c.t.a * 10 + c.t.b[1] * 100 + c.d[1] * 1000 + p.d.length * 10000 + m[k].t.b[0] * 100000 + bytes(m[k].s).length * 1000000 + s.b.length * 10000000;
        o = p.s; arr.pop(); delete st; delete m[k];
    }
    function sc02(uint256 k) external returns (uint256 r) {
        st.x = k; st.t.a = 5; st.d.push(6);
        T storage tp = st.t;
        S memory c = S(st.x, tp, st.d, st.s, st.b);       // storage arguments are copied
        st.x = 99; tp.a = 98; st.d[0] = 97;
        r = c.x * 10000 + c.t.a * 100 + c.d[0]; delete st;
    }
    function cd01(bytes calldata data, uint256[] calldata xs) external pure returns (bytes memory a, uint256 r, bytes4 s) {
        bytes calldata x = data[4:]; bytes calldata y = x[:2]; uint256[] calldata z = xs[1:];
        a = y; r = z.length + z[0] + x.length * 100; s = bytes4(data[:4]);
    }
    struct NS { uint256 a; bytes b; }
    function id(uint256 a) internal pure returns (uint256) { return a; }
    function nw01(uint256 n) external pure returns (uint256 r) {
        bytes memory b0 = new bytes(0); string memory s0 = new string(0); uint256[][] memory nn = new uint256[][](2); NS[] memory ss = new NS[](2);
        address[] memory ad = new address[](1); bytes32[] memory bb = new bytes32[](n); bool[] memory bl = new bool[](n); int8[] memory i8 = new int8[](n);
        string[] memory strs = new string[](n); bytes[] memory bs = new bytes[](n);
        function(uint256) internal pure returns (uint256)[] memory fps = new function(uint256) internal pure returns (uint256)[](2); fps[1] = id;
        r = b0.length + bytes(s0).length + nn.length + ss.length + ad.length + bb.length + bl.length + i8.length + strs.length + bs.length + fps[1](5) + nn[1].length
            + ss[1].b.length + bytes(strs[0]).length + bs[0].length + (bl[0] ? 1 : 0) + uint256(bb[0]) + uint256(uint8(i8[0])) + (ad[0] == address(0) ? 100 : 0);
        bl[n - 1] = true; i8[n - 1] = -3; strs[n - 1] = "tail"; bs[0] = hex"010203";
        r = r * 1000 + (bl[n - 1] ? 1 : 0) + uint256(uint8(i8[n - 1])) + bytes(strs[n - 1]).length * 10 + bs[0].length * 100;
    }
    function nwBig(uint256 n) external pure returns (uint256 r) {
        uint256[] memory a = new uint256[](n); bytes memory b = new bytes(n * 25);
        a[n - 1] = 7; b[n * 25 - 1] = 0x09;
        r = a.length * 1000000 + b.length + a[n - 1] + uint8(b[n * 25 - 1]) + a[0] + uint8(b[0]);
    }
    struct AS { uint256 a; string s; }
    function ab01(bytes calldata data, uint256 k) external pure returns (bytes memory a, bytes memory b, bytes memory c, bytes memory d, uint256 x, string memory y, AS memory z) {
        a = abi.encodeCall(AI.f, (k, "x")); b = abi.encodeWithSelector(AI.f.selector, k, "y"); c = abi.encodeWithSignature("f(uint256,string)", k, "z");
        d = bytes.concat(a, bytes4(0x01020304), abi.encodePacked(k, uint8(1), "s", true));
        (x, y) = abi.decode(data, (uint256, string)); z = abi.decode(abi.encode(AS(k, "s")), (AS));
    }
    function bi01(uint256 a, uint256 b, uint256 mm, bytes memory d) external pure returns (uint256 x, uint256 y, bytes32 k, bytes32 sh, bytes20 rp) {
        x = addmod(a, b, mm); y = mulmod(a, b, mm); k = keccak256(d); sh = sha256(d); rp = ripemd160(d);
    }
    function ec(bytes32 h, uint8 v, bytes32 r, bytes32 s) external pure returns (address) { return ecrecover(h, v, r, s); }
    enum E { A, B, C }
    function mt01() external pure returns (uint256, int256, string memory, bytes4, uint8, uint8) {
        return (type(uint128).max, type(int64).min, type(StructConstructionAndBuiltinCalls).name, type(MI).interfaceId, uint8(type(E).max), uint8(type(E).min));
    }
}
