// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// A re-entry frame's call-out is its app's: P (delegatable) is re-entered by Q, and the frame running P's code
/// calls R, built with --reentrant-calls but not delegatable. R must see P as msg.sender.
contract Recorder {
    address public last;
    uint256 public hits;

    function hit() external {
        last = msg.sender;
        hits += 1;
    }
}

interface IBack {
    function back(address p, address rec) external;
}

interface IPinger {
    function onBack(address rec) external;
}

contract Pinger {
    function go(address other, address rec) external {
        IBack(other).back(address(this), rec);
    }

    // runs in P's frame: P is on the call stack (go -> Q.back -> P.onBack)
    function onBack(address rec) external {
        Recorder(rec).hit();
    }

    // a direct call-out, no re-entry
    function direct(address rec) external {
        Recorder(rec).hit();
    }
}

contract Other {
    function back(address p, address rec) external {
        IPinger(p).onBack(rec);
    }
}
