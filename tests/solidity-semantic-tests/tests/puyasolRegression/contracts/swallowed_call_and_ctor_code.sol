// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A typed call whose callee's fallback swallows the selector returns no
// data; decoding the declared result must revert, not read 0.
interface IFoo {
    function foo() external returns (uint256);
}

contract Swallow {
    uint256 public hits;

    fallback() external {
        hits += 1;
    }
}

contract SwallowedCallCaller {
    Swallow public target;

    constructor() {
        target = new Swallow();
    }

    function callFoo() external returns (uint256) {
        return IFoo(address(target)).foo() + 100;
    }
}

// CodeLengthInConstructor: this contract has no code while its constructor runs, also inside
// internal functions it calls (OZ Initializable's construction check).
contract CodeLengthInConstructor {
    bool public sawNoCode;
    bool public sawNoCodeAsm;

    constructor() {
        sawNoCode = _noCode();
        sawNoCodeAsm = _noCodeAsm();
    }

    function _noCode() internal view returns (bool) {
        return address(this).code.length == 0;
    }

    function _noCodeAsm() internal view returns (bool r) {
        assembly {
            r := iszero(extcodesize(address()))
        }
    }

    function nowNoCode() external view returns (bool) {
        return _noCode() || _noCodeAsm();
    }
}
