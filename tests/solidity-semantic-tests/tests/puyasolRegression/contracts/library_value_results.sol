// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// Public library functions run in place (on EVM a DELEGATECALL) with memory results that fit one AVM value: a
/// literal, a constant, a small fresh object. The caller decodes each into an object of its own and uses it as a
/// value, binds it to a variable, stores it or shares it with another variable, next to a result over 4,096 bytes and
/// through a second library. A result over 4,096 bytes returned from a variable comes back as an object too.
library Words {
    string constant WORD = "abcdefghijklmnopqrstuvwxyz012345";

    function literal() public pure returns (string memory) {
        return "abc";
    }

    function word() public pure returns (string memory) {
        return WORD;
    }

    function pair() public pure returns (bytes memory) {
        return hex"0102";
    }

    function small() public pure returns (uint256[] memory a) {
        a = new uint256[](2);
        a[0] = 1;
    }

    function mixed() public pure returns (bytes memory s, uint256[] memory big) {
        s = "xy";
        big = new uint256[](130);
        big[129] = 5;
    }

    function echo(uint256[] memory x) public pure returns (uint256[] memory) {
        x[0] = 7;
        return x;
    }
}

library Relay {
    function literal() public pure returns (string memory) {
        return Words.literal();
    }

    function big() public pure returns (uint256[] memory) {
        (, uint256[] memory b) = Words.mixed();
        return b;
    }
}

contract LibraryValueResults {
    string stored;

    function returned() external pure returns (string memory) {
        return Words.literal();
    }

    function local() external pure returns (uint256) {
        string memory s = Words.literal();
        return bytes(s).length;
    }

    function store() external returns (string memory) {
        stored = Words.literal();
        return stored;
    }

    function constantWord() external pure returns (string memory) {
        return Words.word();
    }

    function bytesResult() external pure returns (bytes memory) {
        return Words.pair();
    }

    function arrayResult() external pure returns (uint256[] memory) {
        return Words.small();
    }

    function shared() external pure returns (string memory, string memory) {
        string memory s = Words.literal();
        string memory t = s;
        bytes(t)[0] = "z";
        return (s, t);
    }

    function mixed() external pure returns (uint256, uint8, uint256, uint256) {
        (bytes memory s, uint256[] memory big) = Words.mixed();
        return (s.length, uint8(s[1]), big.length, big[129]);
    }

    function relayed() external pure returns (string memory, uint256, uint256) {
        uint256[] memory b = Relay.big();
        return (Relay.literal(), b.length, b[129]);
    }

    function echoed() external pure returns (uint256, uint256, uint256) {
        uint256[] memory a = new uint256[](130);
        uint256[] memory b = Words.echo(a);
        return (a[0], b[0], b.length);
    }
}
