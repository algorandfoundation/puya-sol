// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// A contract-typed local that inline assembly reads, set from `new C()`: the assembly word copy converted the created
/// application as if it were already the declared type's account (puya: "ARC4Decode.value: expression of WType
/// application received"; the full-compilation bench's GroupWalletFactory, `ProxyToken proxy = new ProxyToken(m)`
/// then `call(gas(), proxy, ...)` in assembly). Expectation: the word is the contract's address, as `address(c)`.
contract Child {
    address public master;

    constructor(address m) {
        master = m;
    }
}

contract Factory {
    function declared(address m) external returns (uint256 word, uint256 solidity) {
        Child c = new Child(m);
        assembly {
            word := c
        }
        solidity = uint256(uint160(address(c)));
    }

    function assigned(address m) external returns (uint256 word, uint256 solidity) {
        Child c;
        c = new Child(m);
        assembly {
            word := c
        }
        solidity = uint256(uint160(address(c)));
    }
}
