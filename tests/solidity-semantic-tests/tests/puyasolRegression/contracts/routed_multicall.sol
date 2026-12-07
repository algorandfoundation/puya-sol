// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// --delegate-routes: a self-delegatecall runs the program box the target names
// for the selector ("__cp_r" ++ selector), else "__cp_$delegate". The test
// routes setA's selector to MultiAlt's runtime (same storage layout, setA
// stores 10x): a split contract publishes one program per chunk the same way.
contract Multi {
    uint256 public a;
    uint256 public b;
    address public lastSender;

    function setA(uint256 v) external returns (uint256) { a = v; lastSender = msg.sender; return v + 1; }
    function setB(uint256 v) external returns (uint256) { b = v; return v + 2; }
    function boom() external pure { revert("boom"); }

    /// n self-delegatecalls in one call (--reuse-delegate-copies keeps one copy for all of them).
    function fan(uint256 n) external returns (uint256 sum) {
        for (uint256 i = 0; i < n; i++) {
            (bool ok, bytes memory result) = address(this).delegatecall(abi.encodeCall(this.setB, (i)));
            require(ok, "fan failed");
            sum += abi.decode(result, (uint256));
        }
    }

    function multicall(bytes[] calldata data) external returns (bytes[] memory results) {
        results = new bytes[](data.length);
        for (uint256 i = 0; i < data.length; i++) {
            (bool ok, bytes memory result) = address(this).delegatecall(data[i]);
            if (!ok) {
                assembly { revert(add(result, 32), mload(result)) }
            }
            results[i] = result;
        }
    }
}

contract MultiAlt {
    uint256 public a;
    uint256 public b;
    address public lastSender;

    function setA(uint256 v) external returns (uint256) { a = 10 * v; lastSender = msg.sender; return 10 * v + 1; }
}
