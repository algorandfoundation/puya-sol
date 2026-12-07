// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// External calls with dynamic arrays, strings, bytes, structs with dynamic members and arrays of them, nested arrays,
// signed narrow values, fixed arrays and a 19-parameter method; msg.sender in the callee, a payment, try success, low-
// level calls, a void callee, staticcall, a callee that returns less than its interface declares, a failing callee.
struct S { uint256 a; string s; uint8[] xs; int16 neg; }
error Boom(uint256 code, string why);
contract Callee {
    uint256 public stored;
    function echoDyn(uint256[] calldata a, string calldata s, bytes calldata b) external pure
        returns (uint256[] memory, string memory, bytes memory) { return (a, s, b); }
    function echoStruct(S calldata v) external pure returns (S memory) { return v; }
    function echoStructs(S[] calldata v) external pure returns (S[] memory) { return v; }
    function echoNested(uint256[][] calldata a, string[] calldata ss) external pure returns (uint256[][] memory, string[] memory) { return (a, ss); }
    function echoSigned(int8 a, int64 b, int256 c, int24[] calldata d) external pure returns (int8, int64, int256, int24[] memory) { return (a, b, c, d); }
    function echoFixed(uint16[3] calldata a, bytes4 b, bool c, address d, bytes32 e) external pure
        returns (uint16[3] memory, bytes4, bool, address, bytes32) { return (a, b, c, d, e); }
    function many(uint8 a1, uint16 a2, uint32 a3, uint64 a4, uint128 a5, uint256 a6, int8 a7, int16 a8, bool a9, address a10,
        bytes4 a11, bytes32 a12, string calldata a13, bytes calldata a14, uint256[] calldata a15, int64 a16, uint8 a17, bool a18,
        string calldata a19) external pure returns (bytes32, bytes32)
    {
        return (keccak256(abi.encode(a1, a2, a3, a4, a5, a6, a7, a8, a9, a10)), keccak256(abi.encode(a11, a12, a13, a14, a15, a16, a17, a18, a19)));
    }
    function setStored(uint256 v) external payable returns (uint256) { stored = v; return msg.value; }
    function nothing() external {}
    function who() external view returns (address) { return msg.sender; }
    function fail(string calldata m) external pure { revert(m); }
    function failCustom(uint256 c) external pure { revert Boom(c, "custom"); }
    receive() external payable {}
}
interface IBad { function nothing() external returns (uint256); function stored() external view returns (uint256, uint256); }
contract CallsBetweenContracts {
    Callee public c;
    function setup() external { c = new Callee(); }
    function tDyn() external view returns (bool) {
        uint256[] memory a = new uint256[](3); a[0] = 1; a[1] = type(uint256).max; a[2] = 3;
        (uint256[] memory r, string memory s, bytes memory b) = c.echoDyn(a, "a string that is longer than thirty-two bytes, for sure", hex"010203");
        return keccak256(abi.encode(r, s, b)) == keccak256(abi.encode(a, "a string that is longer than thirty-two bytes, for sure", hex"010203"));
    }
    function tDynEmpty() external view returns (bool) {
        uint256[] memory a = new uint256[](0);
        (uint256[] memory r, string memory s, bytes memory b) = c.echoDyn(a, "", "");
        return r.length == 0 && bytes(s).length == 0 && b.length == 0;
    }
    function mk(uint256 k) internal pure returns (S memory v) {
        v.a = k; v.s = "struct string"; v.xs = new uint8[](2); v.xs[0] = 7; v.xs[1] = 255; v.neg = -2;
    }
    function tStruct() external view returns (bool) {
        S memory v = mk(42);
        S memory r = c.echoStruct(v);
        return keccak256(abi.encode(r)) == keccak256(abi.encode(v)) && r.neg == -2 && r.xs[1] == 255;
    }
    function tStructs() external view returns (bool) {
        S[] memory v = new S[](2); v[0] = mk(1); v[1] = mk(2);
        S[] memory r = c.echoStructs(v);
        return keccak256(abi.encode(r)) == keccak256(abi.encode(v)) && r.length == 2 && r[1].a == 2;
    }
    function tNested() external view returns (bool) {
        uint256[][] memory a = new uint256[][](2); a[0] = new uint256[](1); a[0][0] = 5; a[1] = new uint256[](2); a[1][1] = 9;
        string[] memory ss = new string[](2); ss[0] = "x"; ss[1] = "a second, longer string that spans more than one word";
        (uint256[][] memory r, string[] memory rs) = c.echoNested(a, ss);
        return keccak256(abi.encode(r, rs)) == keccak256(abi.encode(a, ss));
    }
    function tSigned() external view returns (bool) {
        int24[] memory d = new int24[](2); d[0] = -8388608; d[1] = 8388607;
        (int8 a, int64 b, int256 e, int24[] memory rd) = c.echoSigned(-128, type(int64).min, -1, d);
        return a == -128 && b == type(int64).min && e == -1 && rd[0] == -8388608 && rd[1] == 8388607 && rd.length == 2;
    }
    function tFixed() external view returns (bool) {
        uint16[3] memory a = [uint16(1), 65535, 3];
        (uint16[3] memory r, bytes4 b, bool f, address d, bytes32 e) = c.echoFixed(a, 0xdeadbeef, true, address(this), keccak256("e"));
        return r[1] == 65535 && r[2] == 3 && b == 0xdeadbeef && f && d == address(this) && e == keccak256("e");
    }
    function tMany() external view returns (bool) {
        uint256[] memory arr = new uint256[](2); arr[0] = 11; arr[1] = 22;
        (bytes32 h1, bytes32 h2) = c.many(255, 65535, 4000000000, type(uint64).max, type(uint128).max, type(uint256).max, -128, -32768, true,
            address(this), 0x01020304, keccak256("k"), "thirteen", hex"0e0e", arr, type(int64).min, 17, false, "nineteen");
        bytes32 e1 = keccak256(abi.encode(uint8(255), uint16(65535), uint32(4000000000), type(uint64).max, type(uint128).max, type(uint256).max,
            int8(-128), int16(-32768), true, address(this)));
        bytes32 e2 = keccak256(abi.encode(bytes4(0x01020304), keccak256("k"), "thirteen", hex"0e0e", arr, type(int64).min, uint8(17), false, "nineteen"));
        return h1 == e1 && h2 == e2;
    }
    function tWho() external view returns (bool) { return c.who() == address(this); }
    function tValue() external returns (uint256, uint256) { uint256 v = c.setStored{value: 1000}(9); return (v, c.stored()); }
    function tTry() external returns (uint256) { try c.setStored(5) returns (uint256 v) { return v + 100; } catch { return 1; } }
    function tLow() external returns (bool ok, bytes memory d) {
        (ok, d) = address(c).call(abi.encodeWithSignature("setStored(uint256)", 77));
    }
    function tLowCall() external returns (bool ok, uint256 v) {
        bytes memory d;
        (ok, d) = address(c).call(abi.encodeCall(Callee.setStored, (78)));
        v = abi.decode(d, (uint256)) + c.stored();
    }
    function tLowVoid() external returns (bool ok, uint256 n) { bytes memory d; (ok, d) = address(c).call(abi.encodeWithSignature("nothing()")); n = d.length; }
    function tStatic() external view returns (bool ok, uint256 v) {
        bytes memory d;
        (ok, d) = address(c).staticcall(abi.encodeWithSignature("stored()"));
        v = abi.decode(d, (uint256));
    }
    function tBadDecode() external returns (uint256) { return IBad(address(c)).nothing(); }
    function tBadDecode2() external view returns (uint256) { (uint256 a, uint256 b) = IBad(address(c)).stored(); return a + b; }
    function tFail() external view { c.fail("inner failure message that is longer than 32 bytes........"); }
    function tFailCustom() external view { c.failCustom(7); }
    function tPay() external returns (uint256) { payable(address(c)).transfer(5000); return 1; }
    function fund() external payable {}
}
