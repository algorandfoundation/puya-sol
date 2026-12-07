// SPDX-License-Identifier: MIT
pragma solidity >=0.8.28;

/// A `string storage` local as a revert reason, custom-error argument or signature.
contract StorageStringReasons {
    string[] private names;
    error Bad(string s);

    function add(string calldata n) external { names.push(n); }
    function revertLocal(uint256 i) external view { string storage s = names[i]; revert(s); }
    function revertMemory(string memory s) external pure { revert(s); }
    function requireLocal(uint256 i) external view { string storage s = names[i]; require(i == 999, s); }
    function requireMemory(string memory s) external pure { require(false, s); }
    function errorLocal(uint256 i) external view { string storage s = names[i]; revert Bad(s); }
    function errorMemory(string memory s) external pure { revert Bad(s); }
    function sigLocal(uint256 i) external view returns (bytes4) {
        string storage s = names[i];
        return bytes4(abi.encodeWithSignature(s, uint256(1)));
    }
}

/// A storage argument to a memory parameter beside a sibling that rewrites it:
/// via-IR copies it once every argument ran, legacy as it is evaluated.
contract LateStorageArgument {
    string private st;
    uint256[] private sa;
    function h() internal returns (uint256) { st = "X"; return 2; }
    function hp() internal returns (uint256) { sa.push(5); return 3; }
    function ga(uint256[] memory a, uint256 v) internal pure returns (uint256[] memory, uint256) { return (a, v); }
    function g(string memory s, uint256 v) internal pure returns (string memory, uint256) { return (s, v); }
    function call() external returns (string memory, uint256) { st = "abc"; return g(st, h()); }
    function callArray() external returns (uint256[] memory, uint256) { delete sa; sa.push(1); return ga(sa, hp()); }
}
