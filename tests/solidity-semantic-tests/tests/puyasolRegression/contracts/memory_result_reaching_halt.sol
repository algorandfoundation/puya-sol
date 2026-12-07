// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A memory result is the object the function returned, also when the function can reach a Yul `return` or `stop`
// or a `selfdestruct`. Every `t` writes through the result and reads through the argument.

// The halt is in a callee.
contract HaltInCallee {
    function halt(bool c) internal pure { if (c) { assembly { return(0, 0) } } }
    function same(uint256[] memory a, bool c) internal pure returns (uint256[] memory) { halt(c); return a; }
    function t(uint256 n) external pure returns (uint256) {
        uint256[] memory a = new uint256[](n);
        uint256[] memory b = same(a, false);
        b[0] = 7;
        return a[0];
    }
}

// The halt is in the override of one contract; the other contract of the same base has no assembly.
abstract contract SharedBase {
    function g(bool c) internal pure virtual;
    function same(uint256[] memory a, bool c) internal pure returns (uint256[] memory) { g(c); return a; }
    function t(uint256 n) external pure returns (uint256) {
        uint256[] memory a = new uint256[](n);
        uint256[] memory b = same(a, false);
        b[0] = 7;
        return a[0];
    }
}

contract PlainOverride is SharedBase {
    function g(bool c) internal pure override { if (c) { revert(); } }
}

contract HaltingOverride is SharedBase {
    function g(bool c) internal pure override { if (c) { assembly { return(0, 0) } } }
}

// The function holds the halt itself.
contract OwnHalt {
    function same(uint256[] memory a, bool c) internal pure returns (uint256[] memory) {
        if (c) { assembly { return(0, 0) } }
        return a;
    }
    function t(uint256 n) external pure returns (uint256) {
        uint256[] memory a = new uint256[](n);
        uint256[] memory b = same(a, false);
        b[0] = 7;
        return a[0];
    }
}

// A public function holds the halt and is called internally: by another function, and by itself.
contract PublicHalt {
    function same(uint256[] memory a, bool c) public pure returns (uint256[] memory) {
        if (c) { assembly { mstore(0, 5) return(0, 32) } }
        return a;
    }
    function t(uint256 n) external pure returns (uint256) {
        uint256[] memory a = new uint256[](n);
        uint256[] memory b = same(a, false);
        b[0] = 7;
        return a[0];
    }
    // With `n > 0` the halt ends the call: its bytes are this function's result.
    function halted(uint256 n) external pure returns (uint256) {
        same(new uint256[](n), n > 0);
        return 1;
    }

    function keep(uint256[] memory a, uint256 n) public pure returns (uint256[] memory) {
        if (n == 99) { assembly { return(0, 0) } }
        if (n == 0) return a;
        uint256[] memory b = keep(a, n - 1);
        b[0] += 1;
        return a;
    }
    function depth(uint256 n) external pure returns (uint256) {
        uint256[] memory a = new uint256[](1);
        return keep(a, n)[0];
    }

    // The halt of a nested call of the function ends the whole call, not that call alone.
    function down(uint256 n) public pure returns (uint256) {
        if (n == 0) { assembly { mstore(0, 1) return(0, 32) } }
        return n * down(n - 1);
    }
}

// `stop()` in a callee: a struct, two results and a named result.
contract ResultShapes {
    struct Pair { uint256 x; uint256 y; }
    function halt(bool c) internal pure { if (c) { assembly { stop() } } }
    function samePair(Pair memory p, bool c) internal pure returns (Pair memory) { halt(c); return p; }
    function both(uint256[] memory a, bytes memory s, bool c) internal pure returns (uint256[] memory, bytes memory) {
        halt(c);
        return (a, s);
    }
    function named(uint256[] memory a, bool c) internal pure returns (uint256[] memory r) { halt(c); r = a; }
    function t(uint256 n) external pure returns (uint256, uint256, uint256, uint256) {
        Pair memory p = Pair(1, 2);
        Pair memory q = samePair(p, false);
        q.x = 7;
        uint256[] memory a = new uint256[](n);
        bytes memory s = new bytes(n);
        (uint256[] memory b, bytes memory z) = both(a, s, false);
        b[0] = 8;
        z[0] = 0x09;
        uint256[] memory d = named(a, false);
        d[0] += 3;
        return (p.x, a[0], uint8(s[0]), d[0]);
    }
}

// `selfdestruct` in a callee.
contract HaltBySelfdestruct {
    function gone(bool c) internal { if (c) { selfdestruct(payable(msg.sender)); } }
    function same(uint256[] memory a, bool c) internal returns (uint256[] memory) { gone(c); return a; }
    function t(uint256 n) external returns (uint256) {
        uint256[] memory a = new uint256[](n);
        uint256[] memory b = same(a, false);
        b[0] = 7;
        return a[0];
    }
}

library HaltingLibrary {
    function halt(bool c) internal pure { if (c) { assembly { return(0, 0) } } }
    function same(uint256[] memory a, bool c) internal pure returns (uint256[] memory) { halt(c); return a; }
}

// The function is an internal library function.
contract HaltInLibrary {
    function t(uint256 n) external pure returns (uint256) {
        uint256[] memory a = new uint256[](n);
        uint256[] memory b = HaltingLibrary.same(a, false);
        b[0] = 7;
        return a[0];
    }
}

function freeHalt(bool c) pure { if (c) { assembly { return(0, 0) } } }
function freeSame(uint256[] memory a, bool c) pure returns (uint256[] memory) { freeHalt(c); return a; }

// The function is a free function.
contract HaltInFreeFunction {
    function t(uint256 n) external pure returns (uint256) {
        uint256[] memory a = new uint256[](n);
        uint256[] memory b = freeSame(a, false);
        b[0] = 7;
        return a[0];
    }
}
