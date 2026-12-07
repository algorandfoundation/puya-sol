// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// `delete` of a static value array longer than one value (128 words) clears it by page runs.
contract LargeStaticDelete {
    uint256[200] public a;
    uint256 public after_;

    function fill() external {
        for (uint256 i = 0; i < 200; i += 7) a[i] = i + 1;
        after_ = 5;
    }

    function wipe() external {
        delete a;
    }

    function sum() external view returns (uint256 s) {
        for (uint256 i = 0; i < 200; i++) s += a[i];
    }
}
