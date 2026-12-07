// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// A signed `**` whose operands are evaluated once (an unchecked narrow `18 - d`): its sign logic reads them in
// short-circuit and conditional branches. PiMarketplace's getPrice (0.6.12, ported under `unchecked`) scales a
// price feed's answer this way.
contract SignedPowOperands {
    function scale(int256 p, uint8 d) external pure returns (int256) {
        unchecked {
            if (d < 18) return p * (int256(10) ** (18 - d));
            return p / (int256(10) ** (d - 18));
        }
    }

    function powWrapped(int256 b, uint8 d) external pure returns (int256) {
        unchecked { return b ** (18 - d); }
    }

    function powNarrow(int8 b, uint8 e) external pure returns (int8) {
        unchecked { return b ** (e + 1); }
    }

    function powChecked(int256 b, uint8 d) external pure returns (int256) {
        return b ** (18 - d);
    }
}
