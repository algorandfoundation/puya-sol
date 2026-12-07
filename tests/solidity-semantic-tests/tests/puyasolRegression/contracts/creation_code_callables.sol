// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// Creation code outside a constructor body: state-variable initializers and base-constructor arguments. A library
/// function called only there was never emitted ("unresolved root subroutine id"; Synthetix's PurgeableSynth,
/// `maxSupplyToPurgeInUSD = 100000 * SafeDecimalMath.unit()`), and a calldata consumer called there had no frame
/// ("internal calldata consumer has no input frame"; TreasuryMarket's `Ownable(ERC2771Context._msgSender())`).
library Units {
    function unit() external pure returns (uint256) {
        return 1e18;
    }

    function half() public pure returns (uint256) {
        return 5e17;
    }
}

abstract contract TrailingSender {
    /// ERC2771's trailing-sender read; creation calldata is empty on the EVM, so it is msg.sender.
    function _msgSender() internal view returns (address sender) {
        if (msg.data.length >= 20) {
            assembly {
                sender := shr(96, calldataload(sub(calldatasize(), 20)))
            }
        } else {
            sender = msg.sender;
        }
    }
}

contract Owned {
    address public owner;

    constructor(address initialOwner) {
        owner = initialOwner;
    }
}

contract CreationCodeCallables is TrailingSender, Owned {
    uint256 public maxSupply = 100000 * Units.unit();
    uint256 public halfUnit = Units.half();
    address public creator = _msgSender();

    constructor() Owned(_msgSender()) {}

    function check() external view returns (bool, bool) {
        return (creator == owner, owner != address(0));
    }
}
