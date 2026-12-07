// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// A proxy whose own code writes no transient words DELEGATECALLs an
// implementation guarded the way OpenZeppelin's ReentrancyGuardTransient guards
// (tload/tstore of its ERC-7201 slot). Under --delegate-routes the call opens
// a routed copy of the implementation; the copy leaves the words it wrote to
// the proxy's call, and the proxy's exit deletes them.
contract GuardedCounter {
    // keccak256(abi.encode(uint256(keccak256("openzeppelin.storage.ReentrancyGuard")) - 1)) & ~bytes32(uint256(0xff))
    bytes32 private constant GUARD = 0x9b779b17422d0df92223018b32b4d1fa46e071723d6817e2486d003becc55f00;

    uint256 public count;

    error ReentrancyGuardReentrantCall();

    modifier nonReentrant() {
        bool entered;
        assembly { entered := tload(GUARD) }
        if (entered) revert ReentrancyGuardReentrantCall();
        assembly { tstore(GUARD, 1) }
        _;
        assembly { tstore(GUARD, 0) }
    }

    function bump() external nonReentrant returns (uint256) {
        return ++count;
    }
}

contract RoutedProxy {
    // ERC-1967's implementation slot, clear of the implementation's slot 0.
    bytes32 private constant IMPLEMENTATION = 0x360894a13ba1a3210667c828492db98dca3e2076cc3735a920a3ca505d382bbc;

    constructor(address implementation) {
        assembly { sstore(IMPLEMENTATION, implementation) }
    }

    fallback() external payable {
        assembly {
            let implementation := sload(IMPLEMENTATION)
            calldatacopy(0, 0, calldatasize())
            let ok := delegatecall(gas(), implementation, 0, calldatasize(), 0, 0)
            returndatacopy(0, 0, returndatasize())
            switch ok
            case 0 { revert(0, returndatasize()) }
            default { return(0, returndatasize()) }
        }
    }
}
