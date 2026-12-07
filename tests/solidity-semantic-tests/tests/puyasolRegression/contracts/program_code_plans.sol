// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Each program holds its own code, as solc's creation and deployed call graphs split it. What only the constructor
// reaches (a function it alone calls, assembly on raw memory) does not shape the runtime-only program, and what
// only the runtime reaches (functions with memory arrays) is not in the creation program; what the constructor
// leaves for later still works: an internal function it stored as a pointer.
contract CodePlan {
    function(uint256) internal pure returns (uint256) op;
    uint256 public seed;
    bytes32 public built;
    uint256[] public kept;

    constructor(uint256 start, bool triple) {
        seed = start;
        op = triple ? times3 : plus7;
        bytes memory blob = abi.encodePacked(start, uint256(7));
        bytes32 hash;
        assembly {
            hash := keccak256(add(blob, 0x20), mload(blob))
            let free := mload(0x40)
            mstore(free, hash)
            hash := mload(free)
        }
        built = hash;
        onlyAtCreation(start);
    }

    function times3(uint256 x) internal pure returns (uint256) { return 3 * x; }
    function plus7(uint256 x) internal pure returns (uint256) { return x + 7; }
    function onlyAtCreation(uint256 start) internal { for (uint256 i; i < 3; ++i) kept.push(start + i); }

    function applyOp(uint256 x) external view returns (uint256) { return op(x); }
    function swap() external { op = plus7; }
    function sum(uint256[] memory values) external pure returns (uint256 total) {
        uint256[] memory doubled = new uint256[](values.length);
        for (uint256 i; i < values.length; ++i) doubled[i] = 2 * values[i];
        for (uint256 i; i < doubled.length; ++i) total += doubled[i];
    }
    function keptSum() external view returns (uint256 total) {
        uint256[] memory copy = kept;
        for (uint256 i; i < copy.length; ++i) total += copy[i];
    }
}

// The same with a call of the contract to itself, which gives it a runtime-only copy without any option.
contract CodePlanSelfCalling {
    function(uint256) internal pure returns (uint256) op;
    uint256 public seed;

    constructor(uint256 start) {
        seed = start;
        op = square;
        bytes memory blob = abi.encodePacked(start);
        uint256 word;
        assembly { word := mload(add(blob, 0x20)) }
        seed += word;
    }

    function square(uint256 x) internal pure returns (uint256) { return x * x; }
    function applyOp(uint256 x) external view returns (uint256) { return op(x) + seed; }
    function viaSelf(uint256 x) external view returns (uint256) { return this.applyOp(x) + 1; }
}

// A public library function, which this compiler lowers into its caller, stores a pointer to a library function
// at creation. Under solc the library runs by DELEGATECALL and the id it stores is one of its own code, which the
// contract's code does not run (another function under via-IR, a revert under the legacy pipeline); here the id is
// the program's, and the runtime-only program must hold the function to compile at all.
struct CodePlanOps { function(uint256) internal pure returns (uint256) op; uint256 tag; }

function codePlanOps() pure returns (CodePlanOps storage ops) { assembly { ops.slot := 0x1234 } }

library CodePlanSetup {
    function helper(uint256 x) internal pure returns (uint256) { return x + 100; }
    function install() public { CodePlanOps storage ops = codePlanOps(); ops.op = helper; ops.tag = 9; }
}

contract CodePlanLibraryPointer {
    constructor(uint256 start) { CodePlanSetup.install(); codePlanOps().tag += start; }
    function tag() external view returns (uint256) { return codePlanOps().tag; }
    function run(uint256 x) external view returns (uint256) { return codePlanOps().op(x); }
}
