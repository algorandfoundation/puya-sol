// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

import {Collision as CollisionA} from "./type_identity_a.sol";
import {Collision as CollisionB} from "./type_identity_b.sol";

// same-spelled file-level types retain declaration-specific layouts.
contract TypeIdentity {
    function layouts(uint256 a, uint256 b, bool flag)
        external pure returns (uint256, uint256, bool)
    {
        CollisionA memory one = CollisionA(a);
        CollisionB memory two = CollisionB(b, flag);
        return (one.first, two.first, two.second);
    }
}
