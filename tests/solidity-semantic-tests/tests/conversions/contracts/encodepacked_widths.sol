// CUSTOM (puya-sol): abi.encodePacked must use EVM packed widths. Enum was
// the bug — packed as 8-byte native word instead of its 1-byte uint8
// encoding, corrupting keccak hashes and shifting following args. Address
// packing (20 bytes) is EVM-profile only: address_casts_evm.sol.
contract C {
    enum E { A, B, C }
    function pEnum(E e) public pure returns (bytes memory) { return abi.encodePacked(e); }
    function pMix(uint8 x, E e) public pure returns (bytes memory) { return abi.encodePacked(x, e); }
    function pI8neg() public pure returns (bytes memory) { return abi.encodePacked(int8(-3)); }
    function pI128neg() public pure returns (bytes memory) { return abi.encodePacked(int128(-3)); }
}
