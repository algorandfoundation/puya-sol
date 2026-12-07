// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

library SelectorLib {
    function matches() internal view returns (bool) {
        return msg.sig == SelectorContext.probe.selector;
    }
}

function freeMatches() view returns (bool) {
    return msg.sig == SelectorContext.probe.selector;
}

// library/free functions translated without currentContract still know
// every deployable contract's ARC-4-to-EVM selector routes.
contract SelectorContext {
    function probe() external view returns (bool, bool) {
        return (SelectorLib.matches(), freeMatches());
    }
}
