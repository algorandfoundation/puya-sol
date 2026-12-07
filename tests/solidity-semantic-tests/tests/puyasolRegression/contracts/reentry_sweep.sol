// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// --reentrant-calls: a re-entered frame that creates storage and then sends its whole balance (the Uniswap V4
// PositionManager shape: MINT_POSITION, SETTLE_PAIR, SWEEP(native) inside unlockCallback). The vault takes ETH,
// calls out to the caller, which calls the vault back (its frame): the vault records a new position and sends
// address(this).balance to the sink.
interface ISweepVault {
    function mintAndSweep(address payable sink) external;
}

contract SweepCaller {
    function poke(address vault, address payable sink) external {
        ISweepVault(vault).mintAndSweep(sink);
    }
}

contract SweepSink {
    receive() external payable {}

    function bal() external view returns (uint256) {
        return address(this).balance;
    }
}

contract SweepVault {
    mapping(uint256 => uint256) public positions;
    uint256 public nextId = 1;

    function enter(address caller, address payable sink) external payable {
        SweepCaller(caller).poke(address(this), sink);
    }

    function mintAndSweep(address payable sink) external {
        positions[nextId] = 1000 + nextId;
        nextId++;
        sink.transfer(address(this).balance);
    }

    function bal() external view returns (uint256) {
        return address(this).balance;
    }
}
