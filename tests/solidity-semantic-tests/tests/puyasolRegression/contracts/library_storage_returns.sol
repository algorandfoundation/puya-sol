// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// A public library function that returns a storage reference: solc's library ABI returns its uint256 slot, as it
/// passes storage parameters. The EVM entry route encoded the return as the declared `uint256[]` instead, taking
/// `.length` of the slot word (puya: "ArrayLength.array: expression of WType biguint received"; the
/// full-compilation bench's SetLockable, whose SetOwnerEnumerable.findTokensOwned returns `uint256[] storage`).
/// The caller decoded the returned slot as the declared array too ("storage-typed expression did not lower to a
/// slot handle"): both sides of the library ABI carry the slot.
library Owned {
    struct Data {
        mapping(address => uint256[]) tokens;
    }

    function add(Data storage self, address who, uint256 id) public {
        self.tokens[who].push(id);
    }

    function tokensOf(Data storage self, address who) public view returns (uint256[] storage) {
        return self.tokens[who];
    }
}

contract Registry {
    Owned.Data internal data;

    function add(address who, uint256 id) external {
        Owned.add(data, who, id);
    }

    function countOf(address who) external view returns (uint256) {
        return Owned.tokensOf(data, who).length;
    }

    function at(address who, uint256 i) external view returns (uint256) {
        uint256[] storage t = Owned.tokensOf(data, who);
        return t[i];
    }

    function pushVia(address who, uint256 id) external {
        Owned.tokensOf(data, who).push(id);
    }
}
