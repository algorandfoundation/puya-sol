// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// Methods whose own bodies hold inline assembly, called with EVM calldata (`abi.encodeWithSignature`).
contract AsmTarget {
    uint256 public hits;
    uint256 public fallbacks;

    function withAsm(uint256 x) external returns (uint256 r) {
        assembly { r := add(x, 1) }
        hits += r;
    }

    /// Declares one result and returns two words.
    function rawWords(uint256 x) external returns (uint256) {
        hits += x;
        assembly {
            mstore(0, x)
            mstore(32, 7)
            return(0, 64)
        }
    }

    /// Declares no result and returns one word.
    function rawVoid(uint256 x) external {
        hits += x;
        assembly {
            mstore(0, add(x, 3))
            return(0, 32)
        }
    }

    fallback() external { fallbacks += 1; }
}

contract AsmCaller {
    function asmMethod(address t) external returns (bool ok, uint256 hits, uint256 fallbacks) {
        uint256 hitsBefore = AsmTarget(t).hits();
        uint256 fallbacksBefore = AsmTarget(t).fallbacks();
        (ok, ) = t.call(abi.encodeWithSignature("withAsm(uint256)", 41));
        hits = AsmTarget(t).hits() - hitsBefore;
        fallbacks = AsmTarget(t).fallbacks() - fallbacksBefore;
    }

    function rawReturn(address t)
        external returns (bool ok, uint256 size, uint256 first, uint256 second, uint256 fallbacks)
    {
        uint256 fallbacksBefore = AsmTarget(t).fallbacks();
        bytes memory data;
        (ok, data) = t.call(abi.encodeWithSignature("rawWords(uint256)", 5));
        size = data.length;
        if (size >= 64) (first, second) = abi.decode(data, (uint256, uint256));
        fallbacks = AsmTarget(t).fallbacks() - fallbacksBefore;
    }

    function rawVoidReturn(address t) external returns (bool ok, uint256 size, uint256 word, uint256 fallbacks) {
        uint256 fallbacksBefore = AsmTarget(t).fallbacks();
        bytes memory data;
        (ok, data) = t.call(abi.encodeWithSignature("rawVoid(uint256)", 4));
        size = data.length;
        if (size >= 32) word = abi.decode(data, (uint256));
        fallbacks = AsmTarget(t).fallbacks() - fallbacksBefore;
    }

    /// The typed call decodes the first word of the two.
    function typedReturn(address t) external returns (uint256) {
        return AsmTarget(t).rawWords(6);
    }
}
