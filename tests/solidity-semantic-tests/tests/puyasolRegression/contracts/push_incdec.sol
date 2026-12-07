// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// Compound assignment and inc/dec on a storage `.push()` result: the new
// element's slot, after the length grows (packed elements keep their lane).
contract PushIncDec {
    uint256[] a;
    uint8[] b;
    uint256[][] aa;
    uint8[] c;

    function scalar() external returns (uint256, uint256, uint256) {
        uint256 old = a.push()++;
        a.push() += 5;
        return (old, a[0], a[1]);
    }

    function packed() external returns (uint256, uint8, uint8, uint8) {
        b.push() = 9;
        b.push() += 7;
        ++b.push();
        return (b.length, b[0], b[1], b[2]);
    }

    function nested() external returns (uint256, uint256, uint256) {
        aa.push().push() += 3;
        aa[0].push() -= 0;
        return (aa.length, aa[0][0], aa[0].length);
    }

    function underflow() external {
        c.push()--;
    }
}
