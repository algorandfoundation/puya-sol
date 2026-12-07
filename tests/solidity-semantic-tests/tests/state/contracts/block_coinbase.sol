// ============================================================================
// THIS TEST MODIFIED FROM UPSTREAM SOLIDITY
// See inline comments for AVM adaptation notes.
// ============================================================================
contract C {
    // The AVM exposes no proposer for the current block (`block BlkProposer`
    // reads only earlier blocks). The test driver supplies --evm-coinbase so
    // this EVM environment dependency is explicit rather than fabricated.
    // Original EVM expected: specific miner address from test framework.
    function f() public returns (bool) {
        return block.coinbase != address(0);
    }
}
// ----
// f() -> true
// f() -> true
// f() -> true
