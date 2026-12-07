// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Writing through a storage reference returned by an internal function.
contract ReturnedStorageWrite {
    struct Inner { uint256 x; }
    struct W { Inner inner; uint256 y; }
    W w1;
    W w2;

    function pickW(bool c) internal view returns (W storage) {
        return c ? w1 : w2;
    }

    function write(bool c) external returns (uint256, uint256) {
        pickW(c).inner.x = 5;
        return (w1.inner.x, w2.inner.x);
    }
}
