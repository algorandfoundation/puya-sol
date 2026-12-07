// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// --reentrant-calls: a re-entered frame that writes more storage than its own funding covers, then calls another
// contract. The frame holds a copy of every box it writes until its next session.
interface IDCallback {
    function callback(bytes calldata data) external returns (bytes memory);
}

contract DPing {
    uint256 public pings;

    function ping() external {
        pings++;
    }
}

contract DVault {
    mapping(uint256 => uint256) public m;

    function unlock(bytes calldata data) external returns (bytes memory) {
        return IDCallback(msg.sender).callback(data);
    }

    // called from the callback: runs in the vault's frame
    function fill(DPing ping, uint256 from, uint256 count) external returns (uint256 sum) {
        for (uint256 i = from; i < from + count; i++) {
            m[i] = i + 1;
            sum += i + 1;
        }
        ping.ping();
    }
}

contract DCaller is IDCallback {
    function go(address vault, address ping, uint256 from, uint256 count) external returns (uint256) {
        return abi.decode(DVault(vault).unlock(abi.encode(vault, ping, from, count)), (uint256));
    }

    function callback(bytes calldata data) external returns (bytes memory) {
        (address vault, address ping, uint256 from, uint256 count) =
            abi.decode(data, (address, address, uint256, uint256));
        return abi.encode(DVault(vault).fill(DPing(ping), from, count));
    }
}
