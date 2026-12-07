// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

/// WETH for the replay (same code on both legs): an ERC20 like StandInERC20 (every holder starts with INITIAL,
/// open mint, the Permit2 stand-in moves balances) that wraps the redenominated native unit: one native unit is
/// K wei (native.py: k = 1.0001^230400, floored), so deposit credits msg.value * K and withdraw pays wad / K.
contract StandInWETH9 {
    event Transfer(address indexed from, address indexed to, uint256 value);
    event Approval(address indexed owner, address indexed spender, uint256 value);
    event Deposit(address indexed to, uint256 value);
    event Withdrawal(address indexed from, uint256 value);

    uint256 public constant K = 10130819768;
    uint256 public constant INITIAL = 2 ** 128;
    uint8 public constant decimals = 18;
    address public immutable permit2;
    uint256 public totalSupply;
    mapping(address => int256) internal moved;
    mapping(address => mapping(address => uint256)) public allowance;

    constructor(address permit2_) {
        permit2 = permit2_;
    }

    receive() external payable {
        deposit();
    }

    function balanceOf(address holder) public view returns (uint256) {
        return uint256(int256(INITIAL) + moved[holder]);
    }

    function deposit() public payable {
        uint256 wad = msg.value * K;
        moved[msg.sender] += int256(wad);
        totalSupply += wad;
        emit Deposit(msg.sender, wad);
    }

    function withdraw(uint256 wad) external {
        require(balanceOf(msg.sender) >= wad, "StandInWETH9: balance");
        moved[msg.sender] -= int256(wad);
        payable(msg.sender).transfer(wad / K);
        emit Withdrawal(msg.sender, wad);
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
        require(balanceOf(from) >= amount, "StandInWETH9: balance");
        moved[from] -= int256(amount);
        moved[to] += int256(amount);
        emit Transfer(from, to, amount);
    }
}
