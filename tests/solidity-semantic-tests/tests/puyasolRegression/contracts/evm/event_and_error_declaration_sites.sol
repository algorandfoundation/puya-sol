// SPDX-License-Identifier: MIT
pragma solidity ^0.8.22;

// Events and errors declared at file level, in a library, an interface and a base contract; anonymous and overloaded
// events, indexed strings, arrays and structs, storage operands; require and revert in every form.
event Top(uint256 a);
error TopErr(uint256 a);
library L { event LE(uint256 a); error LErr(string s); function emitIt() internal { emit LE(7); } }
interface I { event IE(address indexed who, string s); error IErr(); }
contract B { event BE(uint256 indexed a, uint256 indexed b, uint256 c) anonymous; event Ov(uint256 a); event Ov(uint256 a, uint256 b); }
contract EventAndErrorDeclarationSites is B {
    event Arr(uint256[] xs, bytes b, string indexed s, bytes32[2] indexed fixedArr);
    struct S { uint256 a; string s; }
    event St(S s);
    event Empty();
    event Mix(int8 indexed a, bool indexed b, bytes4 indexed c, int16 d, bytes3 e, address f);
    event IdxDyn(uint256[] indexed xs, bytes indexed b, S indexed s);
    error Named(uint256 a, bytes b);
    uint256[] st;
    string sstr;
    function t1() external { emit Top(1); emit L.LE(2); L.emitIt(); emit I.IE(address(0x1234), "hi"); emit BE(1, 2, 3); emit Ov(1); emit Ov({b: 2, a: 1}); emit Empty(); }
    function t2(uint256[] memory xs) external { emit Arr(xs, hex"0102", "idx", [bytes32(uint256(1)), bytes32(uint256(2))]); emit St(S(5, "five")); }
    function t3(uint256[] memory xs) external { emit Mix(-1, true, 0x01020304, -2, 0x0a0b0c, address(0xbeef)); emit IdxDyn(xs, hex"010203", S(9, "nine")); }
    function t4() external { st.push(1); st.push(2); sstr = "stored string longer than thirty-two bytes!"; emit Arr(st, bytes(sstr), sstr, [bytes32(0), bytes32(0)]); delete st; delete sstr; }
    function er(uint256 k) external pure returns (uint256) {
        if (k == 1) revert TopErr(1); if (k == 2) revert L.LErr("lib"); if (k == 3) revert I.IErr(); if (k == 4) revert Named({b: hex"00", a: 4});
        require(k != 5, TopErr(5)); require(k != 6, L.LErr("six")); require(k != 7); require(k != 8, ""); if (k == 9) revert(); if (k == 10) revert(""); assert(k != 11);
        require(k != 12, "a reason string that is longer than thirty-two bytes, to cross a word");
        return k;
    }
    function erDyn(string memory reason, bool c) external pure returns (uint256) { require(c, reason); return 1; }
}
