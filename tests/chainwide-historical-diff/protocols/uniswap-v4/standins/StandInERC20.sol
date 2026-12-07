// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

/// A replay stand-in for every token in the Uniswap V4 window (same code on both legs). Every holder starts with
/// INITIAL tokens (no funding transactions: mainnet senders held what they spent), balances move from there; open
/// mint (the replay router's payments into the PoolManager); the Permit2 stand-in moves balances without an
/// allowance (it checks nothing itself).
contract StandInERC20 {
    event Transfer(address indexed from, address indexed to, uint256 value);
    event Approval(address indexed owner, address indexed spender, uint256 value);

    address public immutable permit2;
    uint8 public constant decimals = 18;
    uint256 public constant INITIAL = 2 ** 128;
    uint256 public totalSupply;
    mapping(address => int256) internal moved;
    mapping(address => mapping(address => uint256)) public allowance;

    constructor(address permit2_) {
        permit2 = permit2_;
    }

    function balanceOf(address holder) public view returns (uint256) {
        return uint256(int256(INITIAL) + moved[holder]);
    }

    function mint(address to, uint256 amount) external {
        totalSupply += amount;
        moved[to] += int256(amount);
        emit Transfer(address(0), to, amount);
    }

    function approve(address spender, uint256 amount) external returns (bool) {
        allowance[msg.sender][spender] = amount;
        emit Approval(msg.sender, spender, amount);
        return true;
    }

    function transfer(address to, uint256 amount) external returns (bool) {
        _move(msg.sender, to, amount);
        return true;
    }

    function transferFrom(address from, address to, uint256 amount) external returns (bool) {
        if (msg.sender != permit2) {
            uint256 allowed = allowance[from][msg.sender];
            if (allowed != type(uint256).max) allowance[from][msg.sender] = allowed - amount;
        }
        _move(from, to, amount);
        return true;
    }

    function _move(address from, address to, uint256 amount) internal {
        require(balanceOf(from) >= amount, "StandInERC20: balance");
        moved[from] -= int256(amount);
        moved[to] += int256(amount);
        emit Transfer(from, to, amount);
    }
}
