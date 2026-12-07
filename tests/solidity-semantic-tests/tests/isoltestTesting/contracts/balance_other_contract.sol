contract C {
    constructor() payable {
        // Upstream pays 0x1234; on AVM that is application 4660, which a long-lived node
        // eventually creates. No test network reaches application 2^48 - 1.
        payable(address(0xffffffffffff)).transfer(500);
    }
}
// ----
// constructor(), 2000 wei ->
// balance -> 1500
// balance: 0x0000000000000000000000000000000000ffffffffffff -> 500
