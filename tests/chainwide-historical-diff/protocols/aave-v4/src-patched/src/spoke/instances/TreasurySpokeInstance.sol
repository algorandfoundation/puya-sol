// SPDX-License-Identifier: LicenseRef-BUSL
pragma solidity ^0.8.28;

import {TreasurySpoke} from 'src/spoke/TreasurySpoke.sol';

/// @title TreasurySpokeInstance
/// @author Aave Labs
/// @notice Implementation contract for the TreasurySpoke.
contract TreasurySpokeInstance is TreasurySpoke {
  uint64 public constant SPOKE_REVISION = 1;

  /// @dev Constructor.
  constructor() {
    // AAVE-UROS JOINT PATCH (P2): the AVM deploys the implementation as the proxy's own app, so the
    // implementation latch would block the historical initialize(); same patch as the CCTP v2 replay.
    // _disableInitializers();
  }

  /// @notice Initializer.
  /// @param owner The address of the owner.
  function initialize(address owner) external override reinitializer(SPOKE_REVISION) {
    __Ownable_init(owner);
    __Ownable2Step_init();
  }
}
