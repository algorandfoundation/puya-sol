// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// Storage slots derived from scratch memory in assembly: write the key into the scratch words, hash them,
/// then `sload` / `sstore`. Two slots derived this way in one statement list are two words.
contract MemoryDerivedSlots {
    uint256 private constant SEED = 0x87a211a2;

    function mintSelf(uint256 amount) external {
        assembly {
            mstore(0x0c, SEED)
            mstore(0x00, caller())
            let slot := keccak256(0x0c, 0x20)
            sstore(slot, add(sload(slot), amount))
        }
    }

    function mint(address to, uint256 amount) external {
        assembly {
            mstore(0x0c, SEED)
            mstore(0x00, to)
            let slot := keccak256(0x0c, 0x20)
            sstore(slot, add(sload(slot), amount))
        }
    }

    function balanceSelf() external view returns (uint256 r) {
        assembly {
            mstore(0x0c, SEED)
            mstore(0x00, caller())
            r := sload(keccak256(0x0c, 0x20))
        }
    }

    function balanceOf(address owner) external view returns (uint256 r) {
        assembly {
            mstore(0x0c, SEED)
            mstore(0x00, owner)
            r := sload(keccak256(0x0c, 0x20))
        }
    }

    // Both slots held in locals.
    function transfer(address to, uint256 amount) external returns (bool) {
        assembly {
            mstore(0x0c, SEED)
            mstore(0x00, caller())
            let fromSlot := keccak256(0x0c, 0x20)
            let fromBalance := sload(fromSlot)
            if gt(amount, fromBalance) { revert(0, 0) }
            sstore(fromSlot, sub(fromBalance, amount))
            mstore(0x00, to)
            let toSlot := keccak256(0x0c, 0x20)
            sstore(toSlot, add(sload(toSlot), amount))
        }
        return true;
    }

    // Both slots spelled inline.
    function move(address from, address to, uint256 amount) external {
        assembly {
            mstore(0x0c, SEED)
            mstore(0x00, from)
            sstore(keccak256(0x0c, 0x20), sub(sload(keccak256(0x0c, 0x20)), amount))
            mstore(0x00, to)
            sstore(keccak256(0x0c, 0x20), add(sload(keccak256(0x0c, 0x20)), amount))
        }
    }

    // Write one derived slot, write another, read both back.
    function setTwo(address a, address b, uint256 x, uint256 y) external returns (uint256 first, uint256 second) {
        assembly {
            mstore(0x0c, SEED)
            mstore(0x00, a)
            let slotA := keccak256(0x0c, 0x20)
            sstore(slotA, x)
            mstore(0x00, b)
            let slotB := keccak256(0x0c, 0x20)
            sstore(slotB, y)
            first := sload(slotA)
            second := sload(slotB)
        }
    }
}
