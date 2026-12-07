// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// Through one storage pointer: read a word, write another word of the same hashed page, write the first word.
/// The second write may create, grow or shift the page's box after the read saw it.
contract FieldSequences {
    struct S { uint256 a; uint256 b; uint256 c; }
    mapping(uint256 => S) m;

    // Read b, write a, write b.
    function f(uint256 k) external returns (uint256, uint256) {
        S storage s = m[k];
        uint256 x = s.b;
        s.a = 5;
        s.b = x + 7;
        return (s.a, s.b);
    }

    function setC(uint256 k, uint256 v) external { m[k].c = v; }

    // Read c (stored), write a (below the stored range), write c.
    function g(uint256 k) external returns (uint256, uint256, uint256) {
        S storage s = m[k];
        uint256 x = s.c;
        s.a = 5;
        s.c = x + 1;
        return (s.a, s.b, s.c);
    }

    // Read c, write a and b (the box is created, then grown), write c.
    function grow(uint256 k) external returns (uint256) {
        S storage s = m[k];
        uint256 x = s.c;
        s.a = 5;
        s.b = 6;
        s.c = x + 1;
        return 1;
    }

    function viaYul(uint256 k) external returns (uint256 r) {
        S storage s = m[k];
        assembly {
            let x := sload(add(s.slot, 1))
            sstore(s.slot, 5)
            sstore(add(s.slot, 1), add(x, 7))
            r := 1
        }
    }

    function get(uint256 k) external view returns (uint256, uint256, uint256) { return (m[k].a, m[k].b, m[k].c); }
}

contract StakeAndNamespace {
    struct Stake { uint256 amount; uint256 since; }
    struct NS { uint256 a; uint256 b; }
    struct S { uint256 a; uint256 b; uint256 c; }

    uint256[] arr;
    S[] list;
    mapping(uint256 => Stake) stakes;
    // An ERC-7201 namespaced root: a constant slot whose low byte is 0.
    bytes32 private constant NS_SLOT = 0x52c63247e1f47db19d5ce0460030c497f067ca4cebf71ba98eeadabe20bace00;

    function ns() private pure returns (NS storage $) { assembly { $.slot := NS_SLOT } }

    function init() external { arr.push(0); arr.push(0); arr.push(0); list.push(); }

    function elements() external returns (uint256, uint256) {
        uint256 x = arr[1];
        arr[0] = 5;
        arr[1] = x + 7;
        return (arr[0], arr[1]);
    }

    function arrAt(uint256 i) external view returns (uint256) { return arr[i]; }

    function structElement(uint256 i) external returns (uint256) {
        S storage s = list[i];
        uint256 x = s.b;
        s.a = 5;
        s.b = x + 7;
        return 1;
    }

    function listAt(uint256 i) external view returns (uint256, uint256, uint256) {
        return (list[i].a, list[i].b, list[i].c);
    }

    // A new staker: remember the previous amount, stamp the time, add the amount.
    function stake(uint256 who, uint256 amount, uint256 nowTs) external {
        Stake storage s = stakes[who];
        uint256 prev = s.amount;
        s.since = nowTs;
        s.amount = prev + amount;
    }

    function stakeOf(uint256 who) external view returns (uint256, uint256) {
        return (stakes[who].amount, stakes[who].since);
    }

    function nsBump() external returns (uint256, uint256) {
        NS storage $ = ns();
        uint256 x = $.b;
        $.a = 5;
        $.b = x + 7;
        return ($.a, $.b);
    }

    function nsGet() external view returns (uint256, uint256) { NS storage $ = ns(); return ($.a, $.b); }
}
