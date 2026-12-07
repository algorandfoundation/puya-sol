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

// Same-width parameter: a clobbered `pos` silently returns and writes the wrong value.
contract ModifierStorageParamShadow is Positions {
    uint256 public last;

    function closeWide(uint256 pos) internal checkPos(positions[pos]) returns (uint256) {
        last = pos;
        positions[pos].open = false;
        return pos;
    }

    function close(uint256 id) external returns (uint256) {
        return closeWide(id);
    }

    function amountOf(uint256 id) internal checkPos(positions[id]) returns (uint256 pos) {
        pos = positions[id].amount + id;
    }

    function amount(uint256 id) external returns (uint256) {
        return amountOf(id);
    }
}
