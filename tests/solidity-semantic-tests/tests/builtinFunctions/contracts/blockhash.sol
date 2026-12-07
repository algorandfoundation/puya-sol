// ============================================================================
// THIS TEST MODIFIED FROM UPSTREAM SOLIDITY
// ----------------------------------------------------------------------------
// AVM adaptation: blockhash() is a compile error. The AVM has no EVM block hash:
// `block BlkBranch` of round N is block N-1's sha512_256 header hash, and
// `block` reads only rounds between LastValid-1002 and FirstValid.
// The test expects the compile error (test_builtinFunctions.py).
//
// Original EVM expected values:
// f() -> 0x3737373737373737373737373737373737373737373737373737373737373738
// g() -> 0x3737373737373737373737373737373737373737373737373737373737373739
// h() -> 0x373737373737373737373737373737373737373737373737373737373737373a
contract C {
    function test() public returns(bool) {
        // EVM: blockhash of round 1 is non-zero on a live chain
        bytes32 h = blockhash(1);
        return h != bytes32(0);
    }
}
// ----
// test() -> true
