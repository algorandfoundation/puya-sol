// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// calldata empty only at run time is a bare call: receive(), else fallback().
contract EmptySelf {
    uint public r;
    uint public fb;
    receive() external payable { r += 1; }
    fallback() external payable { fb += 1; }
    constructor() payable {}

    function go(bytes calldata d) external returns (uint, uint) {
        (bool ok,) = address(this).call(d);
        require(ok);
        return (r, fb);
    }

    function goValue(bytes calldata d, uint v) external returns (uint, uint) {
        (bool ok,) = address(this).call{value: v}(d);
        require(ok);
        return (r, fb);
    }

    function goDeleg(address t, bytes calldata d) external returns (uint, uint) {
        (bool ok,) = t.delegatecall(d);
        require(ok);
        return (r, fb);
    }

    function goAsm(address t, bytes calldata d) external returns (uint, uint) {
        bytes memory m = d;
        bool ok;
        assembly { ok := delegatecall(gas(), t, add(m, 32), mload(m), 0, 0) }
        require(ok);
        return (r, fb);
    }
}

contract FallbackOnly {
    uint public r;
    uint public fb;
    fallback() external payable { fb += 1; }

    function go(bytes calldata d) external returns (uint, uint) {
        (bool ok,) = address(this).call(d);
        require(ok);
        return (r, fb);
    }

    function goDeleg(address t, bytes calldata d) external returns (uint, uint) {
        (bool ok,) = t.delegatecall(d);
        require(ok);
        return (r, fb);
    }
}

/// A delegatecall target with the callers' layout.
contract EmptyTarget {
    uint public r;
    uint public fb;
    receive() external payable { r += 10; }
    fallback() external payable { fb += 10; }
}

/// A self-call during construction succeeds with no data (no code yet).
contract EmptyCtor {
    uint public fb;
    bool public ok;
    fallback() external payable { fb += 1; }

    constructor(bytes memory d) {
        (ok,) = address(this).call(d);
    }
}
