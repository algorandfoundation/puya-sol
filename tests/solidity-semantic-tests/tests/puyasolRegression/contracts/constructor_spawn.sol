// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

contract Spawn {
    function answer() external pure returns (uint256) { return 42; }
}

library CtorLib {
    function store(uint256 value) internal {
        assembly { sstore(100, value) }
    }
}

contract CtorBase {
    Spawn public child;

    constructor() {
        initialize();
    }

    function initialize() internal {
        deployChild();
        persistValue();
    }

    function deployChild() internal {
        child = new Spawn();
    }

    function persistValue() internal {
        CtorLib.store(91);
    }

    function rawLibraryValue() public view returns (uint256 value) {
        assembly { value := sload(100) }
    }
}

// base-constructor new/MemberAccess-assembly effects force post-init.
contract CtorDerived is CtorBase {
    function childAnswer() external returns (uint256) {
        return child.answer();
    }
}
