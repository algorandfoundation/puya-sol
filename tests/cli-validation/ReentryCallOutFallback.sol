// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

interface Callee {
    function poke(uint256 value) external;
}

contract ReentryCallOutFallback {
    Callee callee;

    fallback() external {
        callee.poke(1);
    }
}
