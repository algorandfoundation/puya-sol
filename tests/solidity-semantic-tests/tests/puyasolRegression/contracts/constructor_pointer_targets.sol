// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

library Scale {
    function tenfold(uint256 x) internal pure returns (uint256) { return x * 10; }
}

function plusOne(uint256 x) pure returns (uint256) { return x + 1; }

contract Base {
    uint256 public seed;

    function twice(uint256 x) public virtual returns (uint256) { return x * 2 + seed; }
    function thrice(uint256 x) public virtual returns (uint256) { return x * 3 + seed; }
    function half(uint256 x) internal virtual returns (uint256) { return x / 2 + seed; }
    function kept(uint256 x) public virtual returns (uint256) { return x + 1000 + seed; }
    function inherited(uint256 x) public returns (uint256) { return x + 2000 + seed; }
    function pair(uint256 x) public virtual returns (uint256[] memory r) {
        r = new uint256[](2);
        r[0] = x;
        r[1] = seed;
    }
}

contract Middle is Base {
    function thrice(uint256 x) public virtual override returns (uint256) { return super.thrice(x) + 100; }
}

/// Each pointer is stored by the constructor or by a state variable initializer, and no function names its target.
/// `viaSelf` and `pairViaSelf` call the pointers from a copy of the program that has no constructor.
contract ConstructorPointerTargets is Middle {
    function(uint256) internal returns (uint256)[] table;
    function(uint256) internal returns (uint256[] memory) pairs;
    function(uint256) internal returns (uint256) initialized = Base.kept;

    constructor() {
        seed = 5;
        table.push(Base.twice);                       // 0: an overridden public function
        table.push(super.thrice);                     // 1: an override that calls the function it overrides
        table.push(Base.half);                        // 2: an overridden internal function
        table.push(ConstructorPointerTargets.own);    // 3: a payable function, by its contract
        table.push(Base.inherited);                   // 4: an inherited function, by its contract
        table.push(plain);                            // 5: a public function
        table.push(inner);                            // 6: an internal function
        table.push(Scale.tenfold);                    // 7: a library function
        table.push(plusOne);                          // 8: a free function
        table.push(initialized);                      // 9: the initializer's pointer
        pairs = Base.pair;
    }

    function twice(uint256 x) public override returns (uint256) { return x * 7 + seed; }
    function thrice(uint256 x) public override returns (uint256) { return x * 9 + seed; }
    function half(uint256 x) internal override returns (uint256) { return x * 11 + seed; }
    function kept(uint256 x) public override returns (uint256) { return x * 13 + seed; }
    function pair(uint256 x) public override returns (uint256[] memory r) {
        r = new uint256[](1);
        r[0] = x + seed;
    }

    function own(uint256 x) public payable returns (uint256) { return x + 20 + seed; }
    function plain(uint256 x) public returns (uint256) { return x + 30 + seed; }
    function inner(uint256 x) internal returns (uint256) { return x + 40 + seed; }

    function run(uint256 i, uint256 x) external returns (uint256) { return table[i](x); }
    function runPair(uint256 x) external returns (uint256[] memory) { return pairs(x); }
    function overrides(uint256 x) external returns (uint256, uint256, uint256, uint256) {
        return (twice(x), thrice(x), half(x), kept(x));
    }

    function viaSelf(uint256 i, uint256 x) external returns (uint256) { return this.run(i, x); }
    function pairViaSelf(uint256 x) external returns (uint256[] memory) { return this.runPair(x); }
}
