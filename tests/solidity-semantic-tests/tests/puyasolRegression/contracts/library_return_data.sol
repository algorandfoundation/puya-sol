// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A public library function runs here in its caller (solc calls it by DELEGATECALL): the caller's assembly then
// sees the call's return data, the ABI encoding of its results, and the library starts with none.
library LibraryReturnDataLib {
    function twice(uint256 x) public pure returns (uint256) { return 2 * x; }
    function pair(uint256 x) public pure returns (uint256, bytes memory) { return (x, abi.encodePacked(uint64(x))); }
    function nothing(uint256) public pure {}
    function sizeSeen() public pure returns (uint256 s) { assembly { s := returndatasize() } }
}

contract LibraryReturnData {
    function afterCall(uint256 x) external pure returns (uint256 r, uint256 size, bytes32 word) {
        r = LibraryReturnDataLib.twice(x);
        assembly { size := returndatasize() returndatacopy(0, 0, 32) word := mload(0) }
    }

    function afterPair(uint256 x) external pure returns (uint256 size, bytes32 head, bytes32 offset, bytes32 length) {
        LibraryReturnDataLib.pair(x);
        assembly {
            size := returndatasize()
            let p := mload(0x40)
            returndatacopy(p, 0, 96)
            head := mload(p)
            offset := mload(add(p, 32))
            length := mload(add(p, 64))
        }
    }

    function afterNothing(uint256 x) external pure returns (uint256 size) {
        LibraryReturnDataLib.twice(x);
        LibraryReturnDataLib.nothing(x);
        assembly { size := returndatasize() }
    }

    function seenInside() external view returns (uint256 seen, uint256 before) {
        (bool ok, ) = address(0x2).staticcall("abc");
        require(ok);
        assembly { before := returndatasize() }
        seen = LibraryReturnDataLib.sizeSeen();
    }
}
