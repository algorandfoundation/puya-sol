// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// CUSTOM regression fixture (NOT vendored / not an original Solidity semantic test).
// Conditional storage-pointer reassignment: the named layout lowered `p = a2` to a
// compile-time alias rebind that applied unconditionally inside the if-branch (and
// had to refuse it); slot storage makes `p` a runtime slot handle.
contract CondStoragePtrReassign {
    uint256[] a1;
    uint256[] a2;

    function f(bool c) external returns (uint256) {
        uint256[] storage p = a1;
        if (c) {
            p = a2;
        }
        p.push(1);
        return p.length;
    }

    function lengths() external view returns (uint256, uint256) { return (a1.length, a2.length); }
}
