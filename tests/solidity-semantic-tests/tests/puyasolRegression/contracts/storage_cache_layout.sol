// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

/// storage/: word cache keys, nested fixed-array layout, transient index, bytes writes.
contract StoreWalk {
    struct Node { uint256 next; uint256 val; }
    mapping(uint256 => Node) nodes;

    function link(uint256 a, uint256 b) external { nodes[a].next = b; }
    function val(uint256 a) external view returns (uint256) { return nodes[a].val; }

    /// `n` keeps naming nodes[cur] as it was bound; the read is of the new `cur`.
    function walk(uint256 cur, uint256 v) external returns (uint256) {
        Node storage n = nodes[cur];
        cur = n.next;
        n.val = v;
        return nodes[cur].val;
    }

    function step(uint256 k, uint256 v) external returns (uint256) {
        Node storage n = nodes[k];
        k = k + 1;
        n.next = v;
        return nodes[k].next;
    }
}

contract StoreNested {
    uint8[1][3][] a;

    function readWhole() external returns (uint8[1][3][] memory) {
        delete a;
        a.push();
        a[0][1][0] = 5;
        return a;
    }

    function writeWhole() external returns (uint8, uint8, uint8) {
        uint8[1][3][] memory m = new uint8[1][3][](1);
        m[0][2][0] = 9;
        a = m;
        return (a[0][0][0], a[0][1][0], a[0][2][0]);
    }

    function deleteWhole() external returns (uint8) {
        delete a;
        a.push();
        a[0][1][0] = 5;
        delete a;
        a.push();
        return a[0][1][0];
    }
}

contract StoreTransient {
    bool transient locked;
    uint256 transient count;

    function toggle(uint256 n) external returns (uint256) {
        for (uint256 i = 0; i < n; i++) {
            locked = true;
            count += 1;
            locked = false;
        }
        return count;
    }
}

contract StoreBytes {
    mapping(uint256 => bytes) names;

    function cycle(uint256 k) external returns (bytes memory, bytes memory, bytes memory) {
        names[k] = "abc";
        bytes memory a = names[k];
        names[k] = "0123456789012345678901234567890123456789";
        bytes memory b = names[k];
        names[k] = "x";
        return (a, b, names[k]);
    }

    /// The long value's chunks are cleared when a short one replaces it.
    function shrink(uint256 k) external returns (uint256) {
        names[k] = "0123456789012345678901234567890123456789";
        names[k] = "y";
        names[k].push("z");
        bytes storage s = names[k];
        uint256 w;
        assembly { mstore(0, s.slot) w := sload(add(keccak256(0, 32), 0)) }
        return w;
    }
}
