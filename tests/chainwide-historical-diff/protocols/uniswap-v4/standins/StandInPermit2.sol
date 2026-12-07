// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

interface IStandInToken {
    function transferFrom(address from, address to, uint256 amount) external returns (bool);
}

/// A replay stand-in for Permit2 (same code on both legs): the allowance-transfer surface PositionManager and
/// UniversalRouter use, with no allowance, expiry, nonce or signature checks (user signatures name mainnet
/// addresses and chain). Tokens are StandInERC20s that let it move balances.
contract StandInPermit2 {
    struct PermitDetails { address token; uint160 amount; uint48 expiration; uint48 nonce; }
    struct PermitSingle { PermitDetails details; address spender; uint256 sigDeadline; }
    struct PermitBatch { PermitDetails[] details; address spender; uint256 sigDeadline; }
    struct AllowanceTransferDetails { address from; address to; uint160 amount; address token; }

    function allowance(address, address, address) external pure returns (uint160, uint48, uint48) {
        return (type(uint160).max, type(uint48).max, 0);
    }

    function approve(address, address, uint160, uint48) external {}

    function permit(address, PermitSingle memory, bytes calldata) external {}

    function permit(address, PermitBatch memory, bytes calldata) external {}

    function transferFrom(address from, address to, uint160 amount, address token) external {
        IStandInToken(token).transferFrom(from, to, amount);
    }

    function transferFrom(AllowanceTransferDetails[] calldata details) external {
        for (uint256 i = 0; i < details.length; i++)
            IStandInToken(details[i].token).transferFrom(details[i].from, details[i].to, details[i].amount);
    }
}
