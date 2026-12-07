// SPDX-License-Identifier: MIT
pragma solidity >=0.8.28;
import {Txn, Global} from "libs/AVM.sol";

// `Txn.sender()` and `Global.currentApplicationAddress()` are raw AVM accounts: an application appears there as
// its escrow. `==` and `!=` compare the bytes, whether the read is written in the comparison or held in a local.
contract RawAccountTarget {
    function direct(address a) external view returns (bool) { return Txn.sender() == a; }
    function swapped(address a) external view returns (bool) { return a == Txn.sender(); }
    function unequal(address a) external view returns (bool) { return Txn.sender() != a; }
    function throughLocal(address a) external view returns (bool) { address s = Txn.sender(); return s == a; }
    function self(address a) external view returns (bool) { return Global.currentApplicationAddress() == a; }
    function selfThroughLocal(address a) external view returns (bool) {
        address s = Global.currentApplicationAddress();
        return s == a;
    }
    // The Solidity view of the same two identities.
    function caller(address a) external view returns (bool) { return msg.sender == a; }
    function own(address a) external view returns (bool) { return address(this) == a; }
}

contract RawAccountRelay {
    function direct(RawAccountTarget t, address a) external returns (bool) { return t.direct(a); }
    function swapped(RawAccountTarget t, address a) external returns (bool) { return t.swapped(a); }
    function unequal(RawAccountTarget t, address a) external returns (bool) { return t.unequal(a); }
    function throughLocal(RawAccountTarget t, address a) external returns (bool) { return t.throughLocal(a); }
    function caller(RawAccountTarget t, address a) external returns (bool) { return t.caller(a); }
}
