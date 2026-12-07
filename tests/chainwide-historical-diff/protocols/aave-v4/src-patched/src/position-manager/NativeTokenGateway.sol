// SPDX-License-Identifier: LicenseRef-BUSL
pragma solidity ^0.8.28;

import {ReentrancyGuardTransient} from 'src/dependencies/openzeppelin/ReentrancyGuardTransient.sol';
import {Address} from 'src/dependencies/openzeppelin/Address.sol';
import {SafeERC20, IERC20} from 'src/dependencies/openzeppelin/SafeERC20.sol';
import {ISpoke} from 'src/spoke/interfaces/ISpoke.sol';
import {INativeWrapper} from 'src/position-manager/interfaces/INativeWrapper.sol';
import {INativeTokenGateway} from 'src/position-manager/interfaces/INativeTokenGateway.sol';
import {PositionManagerBase} from 'src/position-manager/PositionManagerBase.sol';

/// @title NativeTokenGateway
/// @author Aave Labs
/// @notice Gateway to interact with a spoke using the native coin of a chain.
contract NativeTokenGateway is INativeTokenGateway, PositionManagerBase, ReentrancyGuardTransient {
  using SafeERC20 for IERC20;

  /// @inheritdoc INativeTokenGateway
  address public immutable NATIVE_TOKEN_WRAPPER;

  /// @dev Constructor.
  /// @param nativeTokenWrapper_ The address of the native token wrapper contract.
  /// @param initialOwner_ The address of the initial owner.
  constructor(
    address nativeTokenWrapper_,
    address initialOwner_
  ) PositionManagerBase(initialOwner_) {
    require(nativeTokenWrapper_ != address(0), InvalidAddress());
    NATIVE_TOKEN_WRAPPER = nativeTokenWrapper_;
  }

  /// @dev Checks only 'nativeWrapper' can transfer native tokens.
  receive() external payable {
    require(msg.sender == NATIVE_TOKEN_WRAPPER, UnsupportedAction());
  }

  /// @dev Unsupported fallback function.
  fallback() external payable {
    revert UnsupportedAction();
  }

  /// @inheritdoc INativeTokenGateway
  function supplyNative(
    address spoke,
    uint256 reserveId,
    uint256 amount
  ) external payable nonReentrant onlyRegisteredSpoke(spoke) returns (uint256, uint256) {
    require(msg.value * AAVE_UROS_NATIVE_UNIT == amount, NativeAmountMismatch()); // P9: msg.value is microAlgos
    return _supplyNative(spoke, reserveId, msg.sender, amount);
  }

  /// @inheritdoc INativeTokenGateway
  function supplyAsCollateralNative(
    address spoke,
    uint256 reserveId,
    uint256 amount
  ) external payable nonReentrant onlyRegisteredSpoke(spoke) returns (uint256, uint256) {
    require(msg.value * AAVE_UROS_NATIVE_UNIT == amount, NativeAmountMismatch()); // P9: msg.value is microAlgos
    (uint256 suppliedShares, uint256 suppliedAmount) = _supplyNative(
      spoke,
      reserveId,
      msg.sender,
      amount
    );
    ISpoke(spoke).setUsingAsCollateral(reserveId, true, msg.sender);

    return (suppliedShares, suppliedAmount);
  }

  /// @inheritdoc INativeTokenGateway
  function withdrawNative(
    address spoke,
    uint256 reserveId,
    uint256 amount
  ) external nonReentrant onlyRegisteredSpoke(spoke) returns (uint256, uint256) {
    address underlying = _getReserveUnderlying(spoke, reserveId);
    _validateParams(underlying, amount);

    (uint256 withdrawnShares, uint256 withdrawnAmount) = ISpoke(spoke).withdraw(
      reserveId,
      amount,
      msg.sender
    );
    // AAVE-UROS (P8, AVM only): unwrap straight to the caller. On the AVM, WETH paying this contract runs its
    // receive() while it is still executing, a re-entry the AVM rejects; same burn, event and balances.
    IStandInWETH9Payout(NATIVE_TOKEN_WRAPPER).withdrawTo(msg.sender, withdrawnAmount);

    return (withdrawnShares, withdrawnAmount);
  }

  /// @inheritdoc INativeTokenGateway
  function borrowNative(
    address spoke,
    uint256 reserveId,
    uint256 amount
  ) external nonReentrant onlyRegisteredSpoke(spoke) returns (uint256, uint256) {
    address underlying = _getReserveUnderlying(spoke, reserveId);
    _validateParams(underlying, amount);

    (uint256 borrowedShares, uint256 borrowedAmount) = ISpoke(spoke).borrow(
      reserveId,
      amount,
      msg.sender
    );
    // AAVE-UROS (P8, AVM only): unwrap straight to the caller. On the AVM, WETH paying this contract runs its
    // receive() while it is still executing, a re-entry the AVM rejects; same burn, event and balances.
    IStandInWETH9Payout(NATIVE_TOKEN_WRAPPER).withdrawTo(msg.sender, borrowedAmount);

    return (borrowedShares, borrowedAmount);
  }

  /// @inheritdoc INativeTokenGateway
  function repayNative(
    address spoke,
    uint256 reserveId,
    uint256 amount
  ) external payable nonReentrant onlyRegisteredSpoke(spoke) returns (uint256, uint256) {
    require(msg.value * AAVE_UROS_NATIVE_UNIT == amount, NativeAmountMismatch()); // P9: msg.value is microAlgos
    address underlying = _getReserveUnderlying(spoke, reserveId);
    _validateParams(underlying, amount);

    uint256 userTotalDebt = ISpoke(spoke).getUserTotalDebt(reserveId, msg.sender);
    uint256 repayAmount = amount;
    uint256 leftovers;
    if (amount > userTotalDebt) {
      leftovers = amount - userTotalDebt;
      repayAmount = userTotalDebt;
    }

    INativeWrapper(NATIVE_TOKEN_WRAPPER).deposit{value: repayAmount / AAVE_UROS_NATIVE_UNIT}(); // P9
    IERC20(NATIVE_TOKEN_WRAPPER).forceApprove(spoke, repayAmount);
    (uint256 repaidShares, uint256 repaidAmount) = ISpoke(spoke).repay(
      reserveId,
      repayAmount,
      msg.sender
    );

    if (leftovers > 0) {
      Address.sendValue(payable(msg.sender), leftovers / AAVE_UROS_NATIVE_UNIT); // P9
    }

    return (repaidShares, repaidAmount);
  }

  /// @dev `msg.value` verification must be done before calling this.
  function _supplyNative(
    address spoke,
    uint256 reserveId,
    address user,
    uint256 amount
  ) internal returns (uint256, uint256) {
    address underlying = _getReserveUnderlying(spoke, reserveId);
    _validateParams(underlying, amount);

    INativeWrapper(NATIVE_TOKEN_WRAPPER).deposit{value: amount / AAVE_UROS_NATIVE_UNIT}(); // P9
    IERC20(NATIVE_TOKEN_WRAPPER).forceApprove(spoke, amount);
    return ISpoke(spoke).supply(reserveId, amount, user);
  }

  function _validateParams(address underlying, uint256 amount) internal view {
    require(NATIVE_TOKEN_WRAPPER == underlying, NotNativeWrappedAsset());
    require(amount > 0, InvalidAmount());
  }

  /// @dev Multicall is disabled to prevent msg.value reuse across delegatecalls.
  function _multicallEnabled() internal pure override returns (bool) {
    return false;
  }
}

// AAVE-UROS (P9, AVM only): native value on the AVM leg is microAlgos, 10^12 wei each (chainwide.native "round"):
// msg.value checks and native forwards convert at this boundary; token amounts stay wei.
uint256 constant AAVE_UROS_NATIVE_UNIT = 1e12;

/// AAVE-UROS (P8): the WETH stand-in's direct payout.
interface IStandInWETH9Payout {
  function withdrawTo(address to, uint256 wad) external;
}
