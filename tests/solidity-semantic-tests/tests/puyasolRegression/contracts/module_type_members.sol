// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

import "./module_type_members_lib.sol" as M;
import {Shapes} from "./module_type_members_lib.sol";

// A member of a library that names a type (a struct, an enum, a user-defined value type) has no value: as a
// statement it does nothing, reached through a module alias (`M.Shapes.Point;`) or not (`Shapes.Point;`).
contract ModuleTypeMembers {
    function statements() external pure returns (uint256) {
        M.Shapes.Point;
        M.Shapes.Kind;
        M.Shapes.Width;
        Shapes.Point;
        Shapes.Kind;
        return 7;
    }

    function values() external pure returns (uint256) {
        M.Shapes.Point memory p = M.Shapes.Point(3, 4);
        return p.x * 10 + uint256(M.Shapes.Kind.Large) + M.Shapes.Width.unwrap(M.Shapes.Width.wrap(5)) * 100
            + M.Shapes.area(1, 2) * 1000;
    }
}
