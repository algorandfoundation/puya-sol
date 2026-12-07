// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Low-level self-calls whose data is only known at runtime (multicall style):
// in the ARC4 profile the self-call copy answers them through EVM calldata
// routes in its runtime-only program.
contract SelfCallOpaque {
    uint256 public total;

    function add(uint256 x) external returns (uint256) { total += x; return total; }
    function calledBySelf() external view returns (bool) { return msg.sender == address(this); }

    function batch(uint256[] calldata xs) external returns (uint256 last) {
        for (uint256 i = 0; i < xs.length; ++i) {
            bytes memory data = abi.encodeWithSignature("add(uint256)", xs[i]);
            (bool ok, bytes memory result) = address(this).call(data);
            require(ok);
            last = abi.decode(result, (uint256));
        }
    }

    function senderIsSelf() external returns (bool) {
        bytes memory data = abi.encodeWithSelector(bytes4(keccak256("calledBySelf()")));
        (bool ok, bytes memory result) = address(this).call(data);
        require(ok);
        return abi.decode(result, (bool));
    }
}
