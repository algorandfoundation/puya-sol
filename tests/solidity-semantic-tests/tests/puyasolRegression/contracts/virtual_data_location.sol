// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// An external function implemented as public with memory parameters. solc's
// resolveVirtual asserts on that data-location change; naming the function by
// selector beside a constant-slot private parameter used to reach it.
interface IVirtualDataLocation {
    function f(bytes calldata b) external returns (uint256);
}

contract VirtualDataLocationBase is IVirtualDataLocation {
    function f(bytes calldata b) external virtual override returns (uint256) {
        return b.length;
    }
}

contract VirtualDataLocation is VirtualDataLocationBase {
    uint256 private marker = 41;

    function f(bytes memory b) public override returns (uint256) {
        return b.length + 1;
    }

    function _read(bytes32 slot) private view returns (uint256 v) {
        assembly {
            v := sload(slot)
        }
    }

    function selectors() external view returns (bytes4, bytes4, bytes4, uint256) {
        return (IVirtualDataLocation.f.selector, VirtualDataLocationBase.f.selector,
            this.f.selector, _read(bytes32(0)));
    }

    function callBoth(bytes memory b) external returns (uint256, uint256) {
        return (f(b), this.f(b));
    }
}
