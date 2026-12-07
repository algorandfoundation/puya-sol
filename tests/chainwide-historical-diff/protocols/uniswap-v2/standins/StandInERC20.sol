// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

/// A replay stand-in for every token of a Uniswap V2 pair, WETH9 included (same code on both legs). Balances start
/// at zero: a V2 pair reads its absolute balances (mint, swap, burn, skim, sync), so a pair must hold exactly what
/// it was sent. A sender that moves more than it holds is first credited the shortfall (a mint, logged as a Transfer
/// from address zero): mainnet senders held what they spent, and token transactions outside the system are not
/// replayed. A pair never moves more than it holds (its reserves never exceed its balances), so it is never
/// credited. transferFrom checks no allowance: mainnet senders had approved the routers before; approve still
/// records and logs allowances.
contract StandInERC20 {
    event Transfer(address indexed from, address indexed to, uint256 value);
    event Approval(address indexed owner, address indexed spender, uint256 value);

    uint8 public constant decimals = 18;
    uint256 public totalSupply;
    mapping(address => uint256) public balanceOf;
    mapping(address => mapping(address => uint256)) public allowance;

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
        _move(from, to, amount);
        return true;
    }

    function _move(address from, address to, uint256 amount) internal {
        uint256 held = balanceOf[from];
        if (held < amount) {
            uint256 short = amount - held;
            totalSupply += short;
            balanceOf[from] = amount;
            emit Transfer(address(0), from, short);
        }
        balanceOf[from] -= amount;
        balanceOf[to] += amount;
        emit Transfer(from, to, amount);
    }
}
