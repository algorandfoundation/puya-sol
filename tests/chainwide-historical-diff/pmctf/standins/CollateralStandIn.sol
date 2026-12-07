// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

/// The replay stand-in for a ConditionalTokens collateral token (same code on both legs). Balances start at zero.
/// transferFrom (the CTF pulling collateral into a split) first credits `from` any shortfall, logged as a Transfer
/// from address zero: mainnet senders held what they spent, and the token's own history is not replayed. It checks
/// no allowance (mainnet senders had approved the CTF outside the replay). transfer (the CTF paying out a merge or a
/// redemption) is strict: the CTF can only pay what the replayed splits put in.
contract CollateralStandIn {
    event Transfer(address indexed from, address indexed to, uint256 value);
    event Approval(address indexed owner, address indexed spender, uint256 value);

    uint256 public totalSupply;
    mapping(address => uint256) public balanceOf;
    mapping(address => mapping(address => uint256)) public allowance;

    function decimals() external pure returns (uint8) {
        return 6;
    }

    function approve(address spender, uint256 amount) external returns (bool) {
        allowance[msg.sender][spender] = amount;
        emit Approval(msg.sender, spender, amount);
        return true;
    }

    function transfer(address to, uint256 amount) external returns (bool) {
        uint256 held = balanceOf[msg.sender];
        require(held >= amount, "stand-in: transfer exceeds balance");
        balanceOf[msg.sender] = held - amount;
        balanceOf[to] += amount;
        emit Transfer(msg.sender, to, amount);
        return true;
    }

    function transferFrom(address from, address to, uint256 amount) external returns (bool) {
        uint256 held = balanceOf[from];
        if (held < amount) {
            uint256 short = amount - held;
            totalSupply += short;
            held = amount;
            emit Transfer(address(0), from, short);
        }
        balanceOf[from] = held - amount;
        balanceOf[to] += amount;
        emit Transfer(from, to, amount);
        return true;
    }
}
