// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// Six valid inputs the compiler refused, each in one function.
library NamedLikeTypeMembers {
    function max(uint256 a, uint256 b) internal pure returns (uint256) { return a > b ? a : b; }
    function min(uint256 a, uint256 b) internal pure returns (uint256) { return a < b ? a : b; }
    function name(uint256 a) internal pure returns (uint256) { return a + 1; }
    function interfaceId(uint256 a) internal pure returns (uint256) { return a + 2; }
}

library Doubler {
    function double(uint256 a) internal pure returns (uint256) { return a * 2; }
}

contract ValidInputsThatFailed {
    using Doubler for uint256;

    // An unnamed parameter beside one named like the name it was given (`_1`).
    event E(uint256 a, uint256, uint256 _1);

    // A name longer than the 64 bytes of a global state key.
    uint256 public immutable anImmutableWhoseNameIsLongerThanTheSixtyFourBytesAGlobalStateKeyMayHave;
    uint256 public immutable anImmutableWhoseNameIsLongerThanTheSixtyFourBytesAGlobalStateKeyMayHaveToo;

    constructor() {
        anImmutableWhoseNameIsLongerThanTheSixtyFourBytesAGlobalStateKeyMayHave = 41;
        anImmutableWhoseNameIsLongerThanTheSixtyFourBytesAGlobalStateKeyMayHaveToo = 42;
    }

    // A library function named like a member of `type(T)`, used as a value.
    function functionValues(uint256 a, uint256 b) external pure returns (uint256, uint256, uint256, uint256) {
        function(uint256, uint256) pure returns (uint256) g = NamedLikeTypeMembers.max;
        function(uint256, uint256) pure returns (uint256) h = NamedLikeTypeMembers.min;
        function(uint256) pure returns (uint256) n = NamedLikeTypeMembers.name;
        function(uint256) pure returns (uint256) i = NamedLikeTypeMembers.interfaceId;
        return (g(a, b), h(a, b), n(a), i(a));
    }

    // Decoding to no values.
    function decodeNothing(bytes calldata data) external pure returns (uint256) {
        abi.decode(data, ());
        return data.length;
    }

    function emitUnnamed(uint256 x) external returns (uint256) {
        emit E(x, x + 1, x + 2);
        return x + 3;
    }

    // An address literal written with underscores.
    function literalAddress() external pure returns (bool) {
        return 0x52908400098527886E0F7030069857D2E4169EE7 == 0x5290_8400_0985_2788_6E0F_7030_0698_57D2_E416_9EE7;
    }

    // A bound library function named without being called.
    function boundName(uint256 a) external pure returns (uint256) {
        a.double;
        return a.double();
    }

    function longNames() external view returns (uint256) {
        return anImmutableWhoseNameIsLongerThanTheSixtyFourBytesAGlobalStateKeyMayHave * 100
            + anImmutableWhoseNameIsLongerThanTheSixtyFourBytesAGlobalStateKeyMayHaveToo;
    }
}
