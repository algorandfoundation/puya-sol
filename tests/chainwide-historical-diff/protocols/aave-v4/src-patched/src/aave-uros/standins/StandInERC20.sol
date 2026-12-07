// SPDX-License-Identifier: MIT
pragma solidity ^0.8.28;

/// AAVE-UROS JOINT REPLAY stand-in for an external ERC-20 (both legs run this exact source).
/// Users bring their tokens from outside the replay window, so a transfer from an under-funded holder
/// mints the shortfall first, allowances are recorded but never block a transfer, and permit accepts
/// any signature. Balances, supply and events are otherwise ordinary ERC-20 behaviour.
contract StandInERC20 {
  string public name;
  string public symbol;
  uint8 public decimals;
  uint256 public totalSupply;
  mapping(address => uint256) public balanceOf;
  mapping(address => mapping(address => uint256)) public allowance;
  mapping(address => uint256) public nonces;

  event Transfer(address indexed from, address indexed to, uint256 value);
  event Approval(address indexed owner, address indexed spender, uint256 value);

  constructor(string memory name_, string memory symbol_, uint8 decimals_) {
    name = name_;
    symbol = symbol_;
    decimals = decimals_;
  }

  function _ensure(address holder, uint256 amount) internal {
    uint256 bal = balanceOf[holder];
    if (bal < amount) {
      uint256 missing = amount - bal;
      balanceOf[holder] = amount;
      totalSupply += missing;
      emit Transfer(address(0), holder, missing);
    }
  }

  function _move(address from, address to, uint256 amount) internal {
    _ensure(from, amount);
    balanceOf[from] -= amount;
    balanceOf[to] += amount;
    emit Transfer(from, to, amount);
  }

  function transfer(address to, uint256 amount) external returns (bool) {
    _move(msg.sender, to, amount);
    return true;
  }

  function transferFrom(address from, address to, uint256 amount) external returns (bool) {
    _move(from, to, amount);
    return true;
  }

  function approve(address spender, uint256 amount) external returns (bool) {
    allowance[msg.sender][spender] = amount;
    emit Approval(msg.sender, spender, amount);
    return true;
  }

  function permit(address owner, address spender, uint256 value, uint256, uint8, bytes32, bytes32) external {
    nonces[owner] += 1;
    allowance[owner][spender] = value;
    emit Approval(owner, spender, value);
  }
}
