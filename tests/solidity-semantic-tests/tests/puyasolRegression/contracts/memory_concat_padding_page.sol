// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// The free pointer stays aligned in via-IR, but the cleanup word following
// byte data need not be aligned and can straddle a scratch page.
contract MemoryConcatPaddingPage {
    function cleanup(uint n) external pure returns (uint, bytes1) {
        bytes memory a = new bytes(n);
        a[n - 1] = 0x71;
        bytes memory b = bytes.concat(a);
        return (b.length, b[n - 1]);
    }
}
