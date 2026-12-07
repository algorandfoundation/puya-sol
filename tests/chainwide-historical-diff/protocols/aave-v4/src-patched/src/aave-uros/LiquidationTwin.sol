// SPDX-License-Identifier: LicenseRef-BUSL
pragma solidity ^0.8.28;

import {LiquidationLogic} from 'src/spoke/libraries/LiquidationLogic.sol';
import {ISpoke} from 'src/spoke/interfaces/ISpoke.sol';

/// AAVE-UROS SPIKE. The AVM stand-in for Aave's externally linked LiquidationLogic library.
/// Deployed by the Spoke's creator (so it is in the Spoke's box family) and reached from the
/// Spoke as an ordinary inner app call. A TEAL pass (twin_pass.py) redirects every storage op to
/// the calling Spoke's boxes, makes address(this) the Spoke's, sends every inner transaction as
/// the Spoke (whose account the Spoke rekeys to this app for the call), and turns the marker
/// payment below into the rekey back.
contract LiquidationTwin {
  function liquidateUser(
    uint256 reservesSlot,
    uint256 userPositionsSlot,
    uint256 positionStatusSlot,
    uint256 dynamicConfigSlot,
    LiquidationLogic.LiquidateUserParams memory params
  ) external returns (bool isUserInDeficit) {
    isUserInDeficit = LiquidationLogic.liquidateUser(
      _reserves(reservesSlot), _userPositions(userPositionsSlot), _positionStatus(positionStatusSlot),
      _dynamicConfig(dynamicConfigSlot), params
    );
    payable(address(uint160(0xdead) << 144)).transfer(0); // above 2^64: an account, not an app id; // marker: rekey the Spoke's account back (twin_pass.py); not to
    // address(this), which latest puya-sol lowers through the self-call (delegate copy) machinery
  }

  function notifyReportDeficit(
    uint256 reservesSlot,
    uint256 userPositionsSlot,
    uint256 positionStatusSlot,
    uint256 reserveCount,
    address user
  ) external {
    LiquidationLogic.notifyReportDeficit(
      _reserves(reservesSlot), _userPositions(userPositionsSlot), _positionStatus(positionStatusSlot), reserveCount, user
    );
    payable(address(uint160(0xdead) << 144)).transfer(0); // above 2^64: an account, not an app id; // marker: rekey the Spoke's account back (twin_pass.py); not to
    // address(this), which latest puya-sol lowers through the self-call (delegate copy) machinery
  }

  function _reserves(uint256 slot) private pure returns (mapping(uint256 => ISpoke.Reserve) storage r) {
    assembly { r.slot := slot }
  }
  function _userPositions(uint256 slot) private pure
    returns (mapping(address => mapping(uint256 => ISpoke.UserPosition)) storage r)
  {
    assembly { r.slot := slot }
  }
  function _positionStatus(uint256 slot) private pure returns (mapping(address => ISpoke.PositionStatus) storage r) {
    assembly { r.slot := slot }
  }
  function _dynamicConfig(uint256 slot) private pure
    returns (mapping(uint256 => mapping(uint32 => ISpoke.DynamicReserveConfig)) storage r)
  {
    assembly { r.slot := slot }
  }
}

interface ILiquidationTwin {
  function liquidateUser(uint256, uint256, uint256, uint256, LiquidationLogic.LiquidateUserParams memory)
    external returns (bool);
  function notifyReportDeficit(uint256, uint256, uint256, uint256, address) external;
}
