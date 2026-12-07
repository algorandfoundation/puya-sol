// SPDX-License-Identifier: MIT
pragma solidity ^0.8.28;

/// AAVE-UROS JOINT REPLAY stand-in for WETH9 (both legs run this exact source).
/// WETH9's interface and events, with the StandInERC20 permissive transfer rule: a transfer from an
/// under-funded holder mints the shortfall first. The replay funds this contract's native balance at
/// genesis so withdrawals of such WETH can still pay out.
/// AVM-leg variant (out-evmabi build only): native values are microAlgos, 10^12 wei each (chainwide.native
/// "round" mode: the EVM leg sends wei rounded to multiples of 10^12, the AVM leg pays value / 10^12). Deposits
/// credit msg.value * 10^12 wei; withdrawals pay wad / 10^12 microAlgos. Token amounts are mainnet's on both legs.
contract StandInWETH9 {
  uint256 internal constant NATIVE_UNIT = 1e12;
  string public name = "Wrapped Ether";
  string public symbol = "WETH";
  uint8 public decimals = 18;
  uint256 public totalSupply;
  mapping(address => uint256) public balanceOf;
  mapping(address => mapping(address => uint256)) public allowance;

  event Approval(address indexed src, address indexed guy, uint256 wad);
  event Transfer(address indexed src, address indexed dst, uint256 wad);
  event Deposit(address indexed dst, uint256 wad);
  event Withdrawal(address indexed src, uint256 wad);

  receive() external payable {
    deposit();
  }

  function deposit() public payable {
    uint256 wad = msg.value * NATIVE_UNIT;
    balanceOf[msg.sender] += wad;
    totalSupply += wad;
    emit Deposit(msg.sender, wad);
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

  function withdraw(uint256 wad) public {
    _ensure(msg.sender, wad);
    balanceOf[msg.sender] -= wad;
    totalSupply -= wad;
    payable(msg.sender).transfer(wad / NATIVE_UNIT);
    emit Withdrawal(msg.sender, wad);
  }

  /// AAVE-UROS (P8): withdraw() paying `to` directly, for the AVM leg's native gateway: on the AVM a payment into
  /// a contract runs its receive(), and the gateway would be re-entered (A->B->A aborts). Same burn, same event.
  function withdrawTo(address to, uint256 wad) public {
    _ensure(msg.sender, wad);
    balanceOf[msg.sender] -= wad;
    totalSupply -= wad;
    payable(to).transfer(wad / NATIVE_UNIT);
    emit Withdrawal(msg.sender, wad);
  }

  function approve(address guy, uint256 wad) public returns (bool) {
    allowance[msg.sender][guy] = wad;
    emit Approval(msg.sender, guy, wad);
    return true;
  }

  function transfer(address dst, uint256 wad) public returns (bool) {
    return transferFrom(msg.sender, dst, wad);
  }

  function transferFrom(address src, address dst, uint256 wad) public returns (bool) {
    _ensure(src, wad);
    balanceOf[src] -= wad;
    balanceOf[dst] += wad;
    emit Transfer(src, dst, wad);
    return true;
  }
}
