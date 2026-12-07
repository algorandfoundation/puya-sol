// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// An external library function taking a storage reference before calldata arrays, called internally
/// (inlined): its rebuilt calldata holds the reference as one word, its EVM slot, so the arrays after it keep
/// their offsets. Shape of Folks RewardLogic.updateLoanPoolsRewardIndexes.
library StorageRefLib {
    function sum(mapping(uint16 => uint256) storage weights, uint16[] calldata ids, uint8[][] calldata counts)
        external
        view
        returns (uint256 total)
    {
        for (uint256 i = 0; i < ids.length; ++i)
            for (uint256 j = 0; j < counts[i].length; ++j)
                total += weights[ids[i]] * counts[i][j];
    }

    /// The reference's word in this call's calldata (EVM: the mapping's slot).
    function refWord(mapping(uint16 => uint256) storage, uint16[] calldata ids) external pure returns (uint256, uint256) {
        return (uint256(bytes32(msg.data[4:36])), ids.length);
    }

    /// A hashed object's member: its slot is keccak + offset, built at runtime.
    function innerWord(Inner storage inner, uint16[] calldata ids) external view returns (uint256, uint256, uint256) {
        return (uint256(bytes32(msg.data[4:36])), ids.length, inner.y);
    }
}

struct Inner {
    uint256 x;
    uint256 y;
}

struct Outer {
    uint256 tag;
    Inner inner;
}

contract LibraryStorageRefCalldata {
    uint256 private a;
    uint256 private b;
    mapping(uint16 => uint256) private weights;   // slot 2
    mapping(uint16 => Outer) private outers;      // slot 3

    function setWeight(uint16 id, uint256 w) external {
        weights[id] = w;
    }

    function total(uint16[] calldata ids, uint8[][] calldata counts) external view returns (uint256) {
        return StorageRefLib.sum(weights, ids, counts);
    }

    function refWord(uint16[] calldata ids) external view returns (uint256, uint256) {
        return StorageRefLib.refWord(weights, ids);
    }

    function innerWord(uint16 key, uint256 y, uint16[] calldata ids) external returns (uint256, uint256, uint256) {
        outers[key].inner.y = y;
        return StorageRefLib.innerWord(outers[key].inner, ids);
    }
}
