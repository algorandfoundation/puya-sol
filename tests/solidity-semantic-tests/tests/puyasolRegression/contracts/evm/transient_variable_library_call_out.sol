// SPDX-License-Identifier: MIT
pragma solidity ^0.8.28;

// --reentrant-calls: the pool calls out from a library function. The frame that call re-enters writes a transient
// state variable; the outer frame reads it after the call, and it reads zero after the transaction.
interface ICallback {
    function callback(uint256 x) external returns (uint256);
}

library CallOut {
    function to(address who, uint256 x) internal returns (uint256) {
        return ICallback(who).callback(x);
    }
}

contract TransientPool {
    uint256 transient pending;
    uint256 public total;

    function viaLibrary(uint256 x) external returns (uint256 r) {
        r = CallOut.to(msg.sender, x);
        r += pending;
    }

    function inPlace(uint256 x) external returns (uint256 r) {
        r = ICallback(msg.sender).callback(x);
        r += pending;
    }

    function add(uint256 x) external {
        pending += x;
        total += x;
    }

    function pendingNow() external view returns (uint256) {
        return pending;
    }
}

contract CallbackRouter is ICallback {
    TransientPool public pool;

    function setPool(address p) external {
        pool = TransientPool(p);
    }

    function goViaLibrary(uint256 x) external returns (uint256) {
        return pool.viaLibrary(x);
    }

    function goInPlace(uint256 x) external returns (uint256) {
        return pool.inPlace(x);
    }

    function callback(uint256 x) external returns (uint256) {
        pool.add(x);
        return x;
    }
}
