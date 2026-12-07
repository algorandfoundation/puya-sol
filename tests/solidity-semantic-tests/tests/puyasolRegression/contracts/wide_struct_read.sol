// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A storage struct wider than 8 words, copied to memory in one read: field k sits at byte 32k of the
// decoded words, past the 255-byte reach of `extract`'s immediate offset from field 8 on (Aave V4's Hub
// `getAsset` failed to compile with "invalid immediate").
contract WideStructRead {
    struct Wide { uint256 f0; uint256 f1; uint256 f2; uint256 f3; uint256 f4;
                  uint256 f5; uint256 f6; uint256 f7; uint256 f8; uint256 f9; }
    Wide internal w;

    function set(uint256 base) external returns (uint256) {
        w = Wide(base, base + 1, base + 2, base + 3, base + 4, base + 5, base + 6, base + 7, base + 8, base + 9);
        return base;
    }

    function get() external view returns (Wide memory) {
        return w;
    }

    function tail() external view returns (uint256, uint256) {
        Wide memory m = w;
        return (m.f8, m.f9);
    }
}
