// SPDX-License-Identifier: MIT
pragma solidity >=0.8.28;

contract FunctionStorageInterior {
    function() internal[][] rows;
    function append(function() internal[] storage target) internal { target.push(); }
    function nested() external { rows.push(); append(rows[0]); }
    function lengths() external view returns (uint256, uint256, uint256) {
        return (rows.length, rows[0].length, rows[rows.length - 1].length);
    }
}
