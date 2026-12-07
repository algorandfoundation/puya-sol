// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// new with a payment and constructor arguments of every kind (an array, a string, a struct with dynamic members, a
// signed value, an address, bytes); revert and require with strings of 0, 31, 32 and more bytes, with a run-time
// string, bare, with custom errors that carry dynamic, static and no arguments, and assert.
struct S { uint256 a; string s; uint8[] xs; int16 neg; }
error Dyn(string why, uint256[] codes, bytes blob);
error Plain(uint8 a, int16 b, address c, bool d);
error Empty();
contract Child {
    uint256[] public arr; string public str; S public st; int8 public x; address public owner; uint256 public paid; bytes public blob;
    constructor(uint256[] memory a, string memory s, S memory v, int8 x_, address owner_, bytes memory b) payable {
        arr = a; str = s; st = v; x = x_; owner = owner_; paid = msg.value; blob = b;
    }
    function digest() external view returns (bytes32) { return keccak256(abi.encode(arr, str, st.a, st.s, st.neg, x, owner, paid, blob)); }
    function setStored(uint256 v) external returns (uint256) { paid = v; return v; }
}
contract ChildCreationAndRevertForms {
    Child public c;
    function fund() external payable {}
    function mk() internal pure returns (uint256[] memory a, S memory v) {
        a = new uint256[](3); a[0] = 1; a[1] = 2; a[2] = type(uint256).max;
        v.a = 9; v.s = "struct member string, longer than thirty-two bytes"; v.xs = new uint8[](1); v.xs[0] = 200; v.neg = -300;
    }
    function create() external returns (bool) {
        (uint256[] memory a, S memory v) = mk();
        c = new Child{value: 1000}(a, "ctor string argument", v, -7, address(this), hex"00ff00");
        return c.digest() == keccak256(abi.encode(a, "ctor string argument", v.a, v.s, v.neg, int8(-7), address(this), uint256(1000), hex"00ff00"));
    }
    function rLong() external pure { revert("a revert reason that is definitely longer than thirty-two bytes, to cross a word"); }
    function rEmpty() external pure { revert(""); }
    function rBare() external pure { revert(); }
    function rReq(bool ok) external pure { require(ok); }
    function rReqEmpty(bool ok) external pure { require(ok, ""); }
    function rReq31(bool ok) external pure { require(ok, "exactly thirty-one bytes long.."); }
    function rReq32(bool ok) external pure { require(ok, "exactly thirty-two bytes long..!!"); }
    function rDynMsg(string calldata m) external pure { revert(m); }
    function rDyn(uint256 n) external pure {
        uint256[] memory codes = new uint256[](n); for (uint256 i = 0; i < n; i++) codes[i] = i + 1;
        revert Dyn("dynamic error", codes, hex"aabbcc");
    }
    function rPlain() external view { revert Plain(255, -2, address(this), true); }
    function rEmptyErr() external pure { revert Empty(); }
    function rAssert(uint256 a) external pure { assert(a == 0); }
}
