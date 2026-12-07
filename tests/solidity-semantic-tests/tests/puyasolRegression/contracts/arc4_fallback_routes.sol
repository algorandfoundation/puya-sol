// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// ARC-4 profile: receive() answers a bare application call and fallback() an
/// unmatched selector; neither is an ARC-4 method. The non-payable guard of a
/// fallback stays in its body, and a contract whose routed methods all reject
/// value hoists one guard ahead of the router, after a bare call reaches
/// receive() and before one reaches a non-payable fallback.
contract ReceiveAndFallback {
    uint256 public hits;
    uint256 public value;
    bytes public last;

    receive() external payable {
        hits += 1;
        value += msg.value;
    }

    fallback(bytes calldata data) external payable returns (bytes memory) {
        hits += 10;
        value += msg.value;
        last = data;
        return abi.encode(data.length);
    }

    function g() external pure returns (uint256) {
        return 1;
    }

    function h() external pure returns (uint256) {
        return 2;
    }

    function k() external pure returns (uint256) {
        return 3;
    }
}

/// A non-payable fallback beside one method: per-method guards.
contract PlainFallback {
    uint256 public hits;

    fallback() external {
        hits += 10;
    }

    function g() external pure returns (uint256) {
        return 1;
    }
}

/// A non-payable fallback beside three methods: the hoisted guard precedes the bare route too.
contract FallbackHoist {
    uint256 public hits;

    fallback() external {
        hits += 10;
    }

    function g() external pure returns (uint256) {
        return 1;
    }

    function h() external pure returns (uint256) {
        return 2;
    }

    function k() external pure returns (uint256) {
        return 3;
    }
}

/// receive() beside three methods: the hoisted guard follows the bare route.
contract ReceiveHoist {
    uint256 public hits;

    receive() external payable {
        hits += 1;
    }

    function g() external pure returns (uint256) {
        return 1;
    }

    function h() external pure returns (uint256) {
        return 2;
    }

    function k() external pure returns (uint256) {
        return 3;
    }
}

/// No ARC-4 method at all: the program still deploys and routes.
contract FallbackOnly {
    fallback() external payable {}
}
