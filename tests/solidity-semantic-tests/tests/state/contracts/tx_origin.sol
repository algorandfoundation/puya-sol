// ============================================================================
// THIS TEST MODIFIED FROM UPSTREAM SOLIDITY
// See inline comments for AVM adaptation notes.
// ============================================================================
contract C {
    // AVM: tx.origin is a compile error (no origin distinct from msg.sender;
    // in an inner app call `txn Sender` is the calling application's address).
    // Original EVM expected:
    //   f() -> 0x9292929292929292929292929292929292929292 (x3)
    function f() public returns (bool) {
        return tx.origin != address(0);
    }
}
// ----
// f() -> true
// f() -> true
// f() -> true
