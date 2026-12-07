// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// Wormhole NTT's shape (HubPortal): NttManager._handleMsg calls _handleTransfer, which calls the virtual
/// _enqueueOrConsumeInboundRateLimit; NttManagerNoRateLimiting overrides that, and Portal overrides _handleMsg without
/// calling _handleTransfer. Reachability followed the AST reference `_handleMsg` to the base declaration, so the host's
/// program carried the dead _handleTransfer, whose call (resolved for the host) targets the override nothing emitted
/// (puya: "unable to resolve function reference InstanceMethodTarget(...)").
abstract contract Manager {
    uint256 public handled;

    function executeMsg(uint256 amount) external {
        _handleMsg(amount);
    }

    function _handleMsg(uint256 amount) internal virtual {
        _handleTransfer(amount);
    }

    function _handleTransfer(uint256 amount) internal {
        if (_enqueueOrConsume(amount)) return;
        handled += amount;
    }

    function _enqueueOrConsume(uint256 amount) internal virtual returns (bool) {
        return amount > 100;
    }
}

contract ManagerNoRateLimiting is Manager {
    function _enqueueOrConsume(uint256) internal pure override returns (bool) {
        return false;
    }
}

abstract contract Portal is ManagerNoRateLimiting {
    function _handleMsg(uint256 amount) internal override {
        handled += 2 * amount;
    }
}

contract HubPortal is Portal {}
