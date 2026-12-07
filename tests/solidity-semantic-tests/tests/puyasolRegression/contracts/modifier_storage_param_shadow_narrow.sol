// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// A modifier's `storage` parameter shares its name with a parameter or named
// return of the function it modifies; the two are separate variables.
abstract contract Positions {
    struct Pos { bool open; uint256 amount; }
    mapping(uint256 => Pos) public positions;

    modifier checkPos(Pos storage pos) {
        require(pos.open, "closed");
        _;
    }

    function open(uint256 id, uint256 amount) external {
        positions[id] = Pos(true, amount);
    }

    function isOpen(uint256 id) external view returns (bool) {
        return positions[id].open;
    }
}

// Narrower parameter: the clobbering assignment has a different type.
contract ModifierStorageParamShadowNarrow is Positions {
    function closeNarrow(uint64 pos) internal checkPos(positions[pos]) returns (uint256) {
        positions[pos].open = false;
        return pos;
    }

    function close64(uint64 id) external returns (uint256) {
        return closeNarrow(id);
    }
}
