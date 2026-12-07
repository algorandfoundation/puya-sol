// SPDX-License-Identifier: Apache-2.0
pragma solidity ^0.8.0;

/// CCTP chaindiff stand-in for the tokens the minters handle (USDC, and 0x136471a3 on V2). Not part of the system
/// under test: balances are permissive (a transfer or burn from an underfunded holder mints the shortfall, an
/// allowance is never short), so token state cannot make a replayed call revert. mint/burn are what
/// TokenMinter/TokenMinterV2 call (IMintBurnToken).
contract StandInMintBurnToken {
    mapping(address => uint256) public balanceOf;
    mapping(address => mapping(address => uint256)) public allowance;
    uint256 public totalSupply;
    uint8 public constant decimals = 6;

    event Transfer(address indexed from, address indexed to, uint256 value);
    event Approval(address indexed owner, address indexed spender, uint256 value);

    function _cover(address holder, uint256 amount) private {
        if (balanceOf[holder] < amount) {
            uint256 short = amount - balanceOf[holder];
            balanceOf[holder] += short;
            totalSupply += short;
        }
    }

    function transfer(address to, uint256 amount) external returns (bool) {
        _cover(msg.sender, amount);
        balanceOf[msg.sender] -= amount; balanceOf[to] += amount;
        emit Transfer(msg.sender, to, amount);
        return true;
    }

    function transferFrom(address from, address to, uint256 amount) external returns (bool) {
        _cover(from, amount);
        balanceOf[from] -= amount; balanceOf[to] += amount;
        emit Transfer(from, to, amount);
        return true;
    }

    function approve(address spender, uint256 amount) external returns (bool) {
        allowance[msg.sender][spender] = amount;
        emit Approval(msg.sender, spender, amount);
        return true;
    }

    function mint(address to, uint256 amount) external returns (bool) {
        balanceOf[to] += amount; totalSupply += amount;
        emit Transfer(address(0), to, amount);
        return true;
    }

    function burn(uint256 amount) external {
        _cover(msg.sender, amount);
        balanceOf[msg.sender] -= amount; totalSupply -= amount;
        emit Transfer(msg.sender, address(0), amount);
    }
}
