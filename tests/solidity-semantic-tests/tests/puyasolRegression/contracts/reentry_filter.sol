// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// --reentrant-calls: a frame's overlay index starts with a bit filter of the boxes it lists (a box's bit comes
// from the page number in its name). Slots 0 and 32768, pages 0 and 512, share a bit: the frame writes slot 32768
// and then reads slot 0, which it does not hold. The filter says "maybe", the entries say no, and the read goes on
// to the app's own box.
interface IFCallback {
    function callback(bytes calldata data) external returns (bytes memory);
}

contract FVault {
    uint256 public first;           // slot 0
    uint256[32767] internal gap;    // slots 1 to 32767
    uint256 public far;             // slot 32768

    function set(uint256 value) external {
        first = value;
    }

    function unlock(bytes calldata data) external returns (bytes memory) {
        return IFCallback(msg.sender).callback(data);
    }

    // called from the callback: runs in the vault's frame
    function touch(uint256 value) external returns (uint256) {
        far = value;
        return first + far;
    }
}

contract FCaller is IFCallback {
    function go(address vault, uint256 value) external returns (uint256) {
        return abi.decode(FVault(vault).unlock(abi.encode(vault, value)), (uint256));
    }

    function callback(bytes calldata data) external returns (bytes memory) {
        (address vault, uint256 value) = abi.decode(data, (address, uint256));
        return abi.encode(FVault(vault).touch(value));
    }
}
