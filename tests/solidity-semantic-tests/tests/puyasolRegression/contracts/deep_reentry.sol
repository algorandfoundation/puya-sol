// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// --reentrant-calls at the AVM's call-depth limit: a self-call chain (one app re-entered at every level) and a
// ping-pong between two apps (each re-entered every other level). Every level writes; the writes merge back up.
contract Deep {
    uint256 public count;
    uint256 public deepest;

    function selfChain(uint256 n, uint256 level) external returns (uint256) {
        count += 1;
        if (level > deepest) deepest = level;
        if (n == 0) return count;
        return Deep(address(this)).selfChain(n - 1, level + 1);
    }

    /// the same through low-level self-calls (run by the frame apps under --reentrant-calls)
    function lowChain(uint256 n, uint256 level) external returns (uint256) {
        count += 1;
        if (level > deepest) deepest = level;
        if (n == 0) return count;
        (bool ok, bytes memory r) = address(this).call(abi.encodeCall(this.lowChain, (n - 1, level + 1)));
        require(ok);
        return abi.decode(r, (uint256));
    }
}

contract Ping {
    Pong public pong;
    uint256 public count;

    function set(Pong p) external {
        pong = p;
    }

    function ping(uint256 n) external returns (uint256) {
        count += 1;
        if (n == 0) return count;
        return pong.pong(n - 1);
    }
}

contract Pong {
    Ping public ping;
    uint256 public count;

    function set(Ping p) external {
        ping = p;
    }

    function pong(uint256 n) external returns (uint256) {
        count += 1;
        if (n == 0) return count;
        return ping.ping(n - 1);
    }
}
