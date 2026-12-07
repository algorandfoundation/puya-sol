// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// The streamed copies keep each address's whole 32-byte account (ARC4 profile): storage to storage, memory to
// storage and storage to memory. S is over 4 KB; the arrays are dynamic.
contract AccountCopy {
    struct S { address[] list; uint256[130] pad; }

    address[] internal a;
    address[] internal b;
    S internal s1;
    S internal s2;

    function copy(address x, uint256 n) external returns (address, address, address) {
        b.push(address(0));
        b.push(x);
        a = b;
        s2.list.push(x);
        s1 = s2;
        address[] memory m = new address[](n);
        m[n - 1] = x;
        b = m;
        S memory t = s1;
        return (a[1], b[n - 1], t.list[0]);
    }
}
