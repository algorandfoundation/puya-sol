// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// Functions without results whose last log starts with a value the caller chose.
contract VoidRouteToken {
    event Tag(bytes4 tag) anonymous;
    event Mark(uint256 indexed id) anonymous;
    event Named(bytes4 tag);

    function transferTagged(address, uint256, bytes4 tag) external { emit Tag(tag); }
    function transferMarked(address, uint256, uint256 id) external { emit Mark(id); }
    function transferNamed(address, uint256, bytes4 tag) external { emit Named(tag); }
    function transferLogged(address, uint256, bytes32 word) external {
        assembly { mstore(0, word) log0(0, 8) }
    }
    /// The assembly `return` answers on one path; on the other the function returns.
    function transferEarly(bytes32 word, bool early) external {
        assembly {
            mstore(0, word)
            log0(0, 8)
            if early { return(0, 0) }
        }
    }
}

contract VoidRouteRecord {
    VoidRouteToken token;

    constructor() { token = new VoidRouteToken(); }

    /// SafeERC20's rule: no return data, or return data that decodes to true.
    function safe(bytes memory data) internal returns (uint256 size, bool decoded) {
        (bool ok, bytes memory result) = address(token).call(data);
        require(ok, "call failed");
        size = result.length;
        decoded = result.length == 0 ? true : abi.decode(result, (bool));
    }

    function tagged(bytes4 tag) external returns (uint256, bool) {
        return safe(abi.encodeCall(VoidRouteToken.transferTagged, (address(this), 1, tag)));
    }

    function marked(uint256 id) external returns (uint256, bool) {
        return safe(abi.encodeCall(VoidRouteToken.transferMarked, (address(this), 1, id)));
    }

    function named(bytes4 tag) external returns (uint256, bool) {
        return safe(abi.encodeCall(VoidRouteToken.transferNamed, (address(this), 1, tag)));
    }

    function logged(bytes32 word) external returns (uint256, bool) {
        return safe(abi.encodeCall(VoidRouteToken.transferLogged, (address(this), 1, word)));
    }

    function early(bytes32 word, bool stop) external returns (uint256, bool) {
        return safe(abi.encodeWithSignature("transferEarly(bytes32,bool)", word, stop));
    }

    /// The return data a typed call to a function without results leaves.
    function typed(bytes4 tag) external returns (uint256 size) {
        token.transferTagged(address(this), 1, tag);
        assembly { size := returndatasize() }
    }
}
