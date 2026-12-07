// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// Legacy runs the body at each `_` over the function's own slots: a parameter the body writes reaches the
/// next `_`. Via-IR passes the original arguments each time.
contract ModifierParams {
    uint256 public total;
    modifier twice() { _; _; }
    modifier thrice() { for (uint256 i = 0; i < 3; i++) _; }
    function named(uint256 x) external twice returns (uint256 r) { x += 1; r = x; }
    function narrow(uint8 x) external twice returns (uint8) { x += 100; return x; }
    function signed(int16 x) external thrice returns (int16 r) { x -= 7; r = x; }
    function stored(uint256 x) external twice { x *= 2; total += x; }
    function early(uint64 x, uint64 y) external twice returns (uint64) { x += y; if (x > 10) return x; return 0; }
}

/// A payable method with inline assembly next to non-payable ones.
contract CompatPayable {
    function f() external payable returns (uint256 v) { assembly { v := callvalue() } }
    function g() external pure returns (uint256) { return 1; }
    function h() external pure returns (uint256) { return 2; }
    function k() external pure returns (uint256) { return 3; }
}

/// receive() is routed as __receive() in ARC-4, so it must take value next to three non-payable methods.
contract ReceiveRoute {
    uint256 public hits;
    receive() external payable { hits += 1; }
    function g() external pure returns (uint256) { return 1; }
    function h() external pure returns (uint256) { return 2; }
    function k() external pure returns (uint256) { return 3; }
}

/// --reentrant-calls: self-calls in the constructor (no code yet on EVM: success, no data).
contract OverlayCtorSelf {
    bool public called;
    uint256 public returned;
    bool public sent;
    constructor() {
        (bool ok, bytes memory data) = address(this).call(abi.encodeCall(this.ping, ()));
        called = ok;
        returned = data.length;
        sent = payable(address(this)).send(0);
    }
    function ping() external pure returns (uint256) { return 42; }
    receive() external payable {}
}


/// A non-payable public function with a narrow parameter gets a router-only ABI-entry wrapper: its guard
/// needs no selector gate, and a payable caller's internal call never reaches it.
contract WrappedGuard {
    uint256 public total;

    function price(uint8 n) public returns (uint256) {
        total += n;
        return uint256(n) * 2;
    }

    function buy(uint8 n) external payable returns (uint256) {
        return price(n) + msg.value;
    }
}

/// EVM profile without receive/fallback: a call without arguments and a non-NoOp call are rejected.
contract EvmNoHandler {
    function f() external pure returns (uint256) {
        return 1;
    }
}
