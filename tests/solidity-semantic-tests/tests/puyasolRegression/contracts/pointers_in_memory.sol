// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// PointersInMemory: external function pointers inside memory aggregates round-trip and
// stay callable. Measured on solc 0.8.34 + py-evm (legacy and via-IR agree).
contract PointersInMemory {
    struct Ext { function(uint256) external pure returns (uint256) g; bool on; }

    function ext(uint256 x) external pure returns (uint256) { return x + 1; }
    function twice(uint256 x) external pure returns (uint256) { return x * 2; }

    function inStruct(uint256 x) external view returns (uint256) {
        Ext[] memory es = new Ext[](1);
        es[0] = Ext(this.ext, true);
        Ext memory e = es[0];
        return es[0].on ? e.g(x) : 0;
    }

    function inArray(uint256 x) external view returns (uint256) {
        function(uint256) external pure returns (uint256)[] memory fs =
            new function(uint256) external pure returns (uint256)[](2);
        fs[0] = this.ext;
        fs[1] = this.twice;
        return fs[0](x) * 1000 + fs[1](x);
    }

    function fixedArray(uint256 x) external view returns (uint256) {
        function(uint256) external pure returns (uint256)[2] memory fs = [this.ext, this.twice];
        Ext memory e;
        e.g = fs[1];
        return e.g(fs[0](x));
    }

    function identity() external view returns (bool, bool, bool) {
        Ext[] memory es = new Ext[](2);
        es[0].g = this.twice;
        Ext memory e = es[0];
        return (e.g.selector == this.twice.selector, e.g.address == address(this), es[1].g.address == address(0));
    }
}
