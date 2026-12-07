// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

error Stop(uint256 code);

/// Expectations: solc 0.8.38 on py-evm; legacy and via-IR agree on every function.
contract TupleCallBeforeComponent {
    struct S { uint256 a; uint256 b; }
    uint256 total;
    uint8 n;
    int256 delta;
    bool flag;
    uint256 x;
    uint256[11] table;
    S s;

    function burn() internal returns (uint256) { total -= 1; return total; }
    function bump() internal returns (uint8) { n += 1; return n; }
    function flip() internal returns (uint256) { total -= 1; delta += 1; flag = !flag; return total; }
    function peek() internal view returns (uint256) { return total; }
    function fail(uint256 code) internal pure returns (uint256) { if (code > 0) revert Stop(code); return code; }

    // A call that writes, then a component whose lowering queues a read or a check.
    function ret() external returns (uint256, uint256) { total = 10; return (burn(), total - 1); }
    function retNarrow() external returns (uint8, uint8) { n = 5; return (bump(), n + 1); }
    function assign() external returns (uint256 a, uint256 b) { total = 10; (a, b) = (burn(), total - 1); }
    function declare() external returns (uint256, uint256) {
        total = 10;
        (uint256 a, uint256 b) = (burn(), total - 1);
        return (a, b);
    }
    function divide() external returns (uint256, uint256) { total = 10; return (burn(), total / 2); }
    function negate() external returns (uint256, int256) { total = 10; delta = -5; return (flip(), -delta); }
    function index() external returns (uint256, uint256) {
        total = 10;
        table[9] = 90;
        table[10] = 100;
        return (burn(), table[total]);
    }
    function conditional(bool c) external returns (uint256, uint256) { total = 10; return (burn(), c ? total / 2 : 0); }
    function shortCircuit() external returns (uint256, bool) {
        total = 10;
        flag = false;
        return (flip(), flag && total % 2 == 1);
    }
    function three() external returns (uint256, uint256, uint256) { total = 10; return (total, burn(), total - 1); }
    function nested() external returns (uint256 a, uint256 b, uint256 c) {
        total = 10;
        (a, (b, c)) = (burn(), (total - 1, total));
    }
    function viewCall() external returns (uint256, uint256) { total = 10; return (burn(), peek() - 1); }
    function conditionalTuple(bool c) external returns (uint256, uint256) {
        total = 10;
        (uint256 a, uint256 b) = c ? (burn(), total - 1) : (total - 1, burn());
        return (a, b);
    }
    function pointerBinding() external returns (uint256, uint256, uint256) {
        total = 10;
        s.a = 3;
        (uint256 a, uint256 b, S storage p) = (burn(), total - 1, s);
        return (a, b, p.a);
    }

    // A function with a reference result returns its components one by one.
    function slotInner() internal returns (uint256, uint256, S storage) { return (burn(), total - 1, s); }
    function slotWrite() internal returns (uint256, uint256, S storage) { return (x, x++, s); }
    function memoryInner(uint256[] memory m) internal returns (uint256, uint256, uint256[] memory) {
        return (burn(), total - 1, m);
    }
    function memoryWrite(uint256[] memory m) internal returns (uint256, uint256, uint256[] memory) {
        return (x, x++, m);
    }
    function slotResult() external returns (uint256, uint256, uint256) {
        total = 10;
        s.a = 3;
        (uint256 a, uint256 b, S storage p) = slotInner();
        return (a, b, p.a);
    }
    function slotResultWrite() external returns (uint256, uint256, uint256) {
        x = 1;
        s.a = 3;
        (uint256 a, uint256 b, S storage p) = slotWrite();
        return (a, b, p.a);
    }
    function memoryResult() external returns (uint256, uint256, uint256) {
        total = 10;
        uint256[] memory m = new uint256[](1);
        (uint256 a, uint256 b, uint256[] memory r) = memoryInner(m);
        r[0] = 7;
        return (a, b, m[0]);
    }
    function memoryResultWrite() external returns (uint256, uint256, uint256) {
        x = 1;
        uint256[] memory m = new uint256[](1);
        (uint256 a, uint256 b, uint256[] memory r) = memoryWrite(m);
        r[0] = 7;
        return (a, b, m[0]);
    }

    // Which failure is reported: the earlier component's.
    function payload(uint256 code, uint256 d) external pure returns (uint256, uint256) {
        return (fail(code), code / d);
    }
    function payloadLater(uint256 a, uint256 b, uint256 code) external pure returns (uint256, uint256) {
        return (a + b, fail(code) - 1);
    }

    // Components that need no ordering: reads and checks only, or nothing queued after the call.
    function plainRead() external returns (uint256, uint256) { total = 10; return (burn(), total); }
    function readsOnly(uint256 a, uint256 b) external returns (uint256, uint256) { total = 10; return (total, a - b); }
}
