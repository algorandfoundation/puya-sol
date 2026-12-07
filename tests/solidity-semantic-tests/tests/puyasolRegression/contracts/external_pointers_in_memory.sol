// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// External function pointers of two different types held in memory: struct fields, array elements, a nested
// struct, a struct array, a copy, a tuple assignment, a struct passed to an internal function, `.address`. Each
// function reads the free memory pointer in inline assembly, so its memory is EVM memory.
contract Target {
    function one(uint256 x) external pure returns (uint256) { return x + 1; }
    function two(uint256 x, uint256 y) external pure returns (uint256) { return x * 10 + y; }
}

contract Pointers {
    struct Pair {
        function (uint256) external view returns (uint256) one;
        function (uint256, uint256) external view returns (uint256) two;
    }
    struct Outer { Pair pair; uint256 k; }

    Target target;

    constructor() { target = new Target(); }

    function pair() internal view returns (Pair memory) { return Pair(target.one, target.two); }

    function both(Pair memory p, uint256 x) internal view returns (uint256) { return p.one(x) + p.two(x, 3); }

    function fields(uint256 x) external view returns (uint256) {
        uint256 m; assembly { m := mload(0x40) }
        Pair memory p = pair();
        return p.one(x) + p.two(x, 3);
    }

    function elements(uint256 x) external view returns (uint256) {
        uint256 m; assembly { m := mload(0x40) }
        function (uint256) external view returns (uint256)[] memory ones = new function (uint256) external view returns (uint256)[](1);
        function (uint256, uint256) external view returns (uint256)[] memory twos = new function (uint256, uint256) external view returns (uint256)[](1);
        ones[0] = target.one;
        twos[0] = target.two;
        return ones[0](x) + twos[0](x, 4);
    }

    function nested(uint256 x) external view returns (uint256) {
        uint256 m; assembly { m := mload(0x40) }
        Outer memory o = Outer(pair(), 5);
        Pair[] memory list = new Pair[](1);
        list[0] = pair();
        return o.pair.one(x) + o.pair.two(x, o.k) + list[0].one(x) + list[0].two(x, 6);
    }

    function copies(uint256 x) external view returns (uint256) {
        uint256 m; assembly { m := mload(0x40) }
        Pair memory p = pair();
        Pair memory q = p;
        (function (uint256) external view returns (uint256) a, function (uint256, uint256) external view returns (uint256) b) = (q.one, q.two);
        return a(x) + b(x, 7);
    }

    function passed(uint256 x) external view returns (uint256) {
        uint256 m; assembly { m := mload(0x40) }
        return both(pair(), x);
    }

    function addresses() external view returns (bool, bool) {
        uint256 m; assembly { m := mload(0x40) }
        Pair memory p = pair();
        return (p.one.address == address(target), p.two.address == address(target));
    }
}
