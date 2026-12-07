// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

/// A replay stand-in for every token in the Uniswap V3 window, WETH9 included (same code on both legs). Every holder
/// starts with INITIAL tokens (no funding transactions: mainnet senders held what they spent), balances move from
/// there. transferFrom checks no allowance: mainnet senders had approved the routers before (token transactions are
/// not replayed); approve and the permits (selfPermit*) still record and log allowances.
contract StandInERC20 {
    event Transfer(address indexed from, address indexed to, uint256 value);
    event Approval(address indexed owner, address indexed spender, uint256 value);

    uint8 public constant decimals = 18;
    uint256 public constant INITIAL = 2 ** 128;
    uint256 public totalSupply;
    mapping(address => int256) internal moved;
    mapping(address => mapping(address => uint256)) public allowance;
    mapping(address => uint256) public nonces;

    function balanceOf(address holder) public view returns (uint256) {
        return uint256(int256(INITIAL) + moved[holder]);
    }

    function approve(address spender, uint256 amount) external returns (bool) {
        _approve(msg.sender, spender, amount);
        return true;
    }

    /// EIP-2612 (selfPermit, selfPermitIfNecessary): the signature is not checked
    function permit(address owner, address spender, uint256 value, uint256, uint8, bytes32, bytes32) external {
        nonces[owner]++;
        _approve(owner, spender, value);
    }

    /// DAI's permit (selfPermitAllowed, selfPermitAllowedIfNecessary): the signature is not checked
    function permit(address holder, address spender, uint256, uint256, bool allowed, uint8, bytes32, bytes32) external {
        nonces[holder]++;
        _approve(holder, spender, allowed ? type(uint256).max : 0);
    }

    function transfer(address to, uint256 amount) external returns (bool) {
        _move(msg.sender, to, amount);
        return true;
    }

    function transferFrom(address from, address to, uint256 amount) external returns (bool) {
        _move(from, to, amount);
        return true;
    }

    function _approve(address owner, address spender, uint256 amount) internal {
        allowance[owner][spender] = amount;
        emit Approval(owner, spender, amount);
    }

    function _move(address from, address to, uint256 amount) internal {
        require(balanceOf(from) >= amount, "StandInERC20: balance");
        moved[from] -= int256(amount);
        moved[to] += int256(amount);
        emit Transfer(from, to, amount);
    }
}
