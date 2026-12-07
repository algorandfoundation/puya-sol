// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Loop-invariant storage array bases have their data-region hash computed
// once before the loop; bases a loop can move must keep the per-iteration one.
contract LoopArrayBases {
    struct Bag { uint256[] items; uint8[] small; }
    mapping(uint256 => uint256[]) lists;
    mapping(uint256 => Bag) bags;
    uint256[] arr;

    function fill(uint256 k, uint256 n) external {
        for (uint256 i = 0; i < n; i++) {
            lists[k].push(i + k);
            bags[k].items.push(2 * i);
            bags[k].small.push(uint8(i));
            arr.push(k * 10 + i);
        }
    }

    // A view function reads each invariant length once before the loop.
    function sumState() external view returns (uint256 t) {
        for (uint256 i = 0; i < arr.length; i++) t += arr[i];
    }

    function sumMapping(uint256 k) external view returns (uint256 t) {
        for (uint256 i = 0; i < lists[k].length; i++) t += lists[k][i];
    }

    function sumPointer(uint256 k) external view returns (uint256 t) {
        uint256[] storage l = lists[k];
        for (uint256 i = 0; i < l.length; i++) t += l[i];
    }

    function sumStruct(uint256 k) external view returns (uint256 t, uint256 s) {
        Bag storage b = bags[k];
        uint256 i = 0;
        while (i < b.items.length) { t += b.items[i]; s += b.small[i]; i++; }
    }

    // The pointer moves inside the loop: each iteration reads the new array.
    function sumRebind(uint256 k1, uint256 k2) external view returns (uint256 t) {
        uint256[] storage l = lists[k1];
        for (uint256 i = 0; i < 2; i++) { t += l[i]; l = lists[k2]; }
    }

    // The key moves inside the loop.
    function sumKeys(uint256 k) external view returns (uint256 t) {
        for (uint256 i = 0; i < 2; i++) { t += lists[k][0]; k += 1; }
    }

    // A zero-trip loop over a missing array, then an out-of-range read.
    function empty(uint256 k) external view returns (uint256 t) {
        uint256[] storage l = lists[k];
        for (uint256 i = 0; i < l.length; i++) t += l[i];
        for (uint256 i = 0; i < 1; i++) t += l[i];
    }

    function nested(uint256 k1, uint256 k2) external view returns (uint256 t) {
        uint256[] storage a = lists[k1];
        for (uint256 i = 0; i < a.length; i++)
            for (uint256 j = 0; j < lists[k2].length; j++) t += a[i] * lists[k2][j];
    }

    function write(uint256 k) external returns (uint256 t) {
        uint256[] storage l = lists[k];
        for (uint256 i = 0; i < l.length; i++) { l[i] += 1; l.push(0); if (l.length > 8) break; }
        for (uint256 i = 0; i < l.length; i++) t += l[i];
    }
}
