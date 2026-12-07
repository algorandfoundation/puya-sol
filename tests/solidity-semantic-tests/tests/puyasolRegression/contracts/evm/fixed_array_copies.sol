// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Assignments between fixed storage arrays: the same element type, a wider one, a signed one, struct elements, a
// shorter source, a source too large for one AVM value whose elements convert, a dynamic destination, and an array
// assigned to itself.
// Each function sets a few elements of the source, dirties the destination, assigns, and returns what the
// destination holds.
contract FixedArrayCopies {
    struct P { uint128 x; uint128 y; }

    uint256[8] wordsFrom;
    uint256[8] wordsTo;
    uint8[70] narrow;
    uint16[70] wide;
    int8[70] signedNarrow;
    int16[70] signedWide;
    P[70] pairsFrom;
    P[70] pairsTo;
    uint8[3] shortFrom;
    uint16[5] longTo;
    uint136[130] bigFrom;
    uint256[130] bigTo;
    uint256[3] selfArray;
    uint16[] dynamicTo;
    uint8[] dynamicFrom;
    int16[] signedDynamicTo;

    function sameWords() external returns (uint256, uint256, uint256) {
        wordsFrom[0] = 11; wordsFrom[7] = 77;
        wordsTo[1] = 5;
        wordsTo = wordsFrom;
        return (wordsTo[0], wordsTo[1], wordsTo[7]);
    }

    function widened() external returns (uint16, uint16, uint16, uint16) {
        narrow[0] = 1; narrow[33] = 200; narrow[69] = 255;
        wide[1] = 999; wide[69] = 7;
        wide = narrow;
        return (wide[0], wide[1], wide[33], wide[69]);
    }

    function signExtended() external returns (int16, int16, int16) {
        signedNarrow[0] = -1; signedNarrow[40] = -128; signedNarrow[69] = 127;
        signedWide[40] = 5;
        signedWide = signedNarrow;
        return (signedWide[0], signedWide[40], signedWide[69]);
    }

    function structs() external returns (uint128, uint128, uint128, uint128) {
        pairsFrom[0] = P(1, 2); pairsFrom[69] = P(3, 4);
        pairsTo[1] = P(9, 9);
        pairsTo = pairsFrom;
        return (pairsTo[0].y, pairsTo[1].x, pairsTo[69].x, pairsTo[69].y);
    }

    function shorterSource() external returns (uint16, uint16, uint16, uint16) {
        shortFrom[0] = 4; shortFrom[2] = 6;
        longTo[2] = 50; longTo[3] = 60; longTo[4] = 70;
        longTo = shortFrom;
        return (longTo[0], longTo[2], longTo[3], longTo[4]);
    }

    function overOneValue() external returns (uint256, uint256, uint256, uint256) {
        bigFrom[0] = 1; bigFrom[64] = type(uint136).max; bigFrom[129] = 3;
        bigTo[1] = 8; bigTo[129] = 9;
        bigTo = bigFrom;
        return (bigTo[0], bigTo[1], bigTo[64], bigTo[129]);
    }

    // A dynamic destination: its length becomes the source's, and what it held past that is zeroed.
    function intoDynamic() external returns (uint256, uint16, uint16, uint16) {
        narrow[0] = 9; narrow[69] = 250;
        delete dynamicTo;
        for (uint256 i = 0; i < 75; i++) dynamicTo.push(600);
        dynamicTo = narrow;
        uint256 length = dynamicTo.length;
        dynamicTo.push();
        return (length, dynamicTo[0], dynamicTo[69], dynamicTo[70]);
    }

    function dynamicIntoDynamic() external returns (uint256, uint16, uint16, int16, int16) {
        delete dynamicFrom;
        dynamicFrom.push(3); dynamicFrom.push(254);
        delete dynamicTo;
        for (uint256 i = 0; i < 4; i++) dynamicTo.push(700);
        dynamicTo = dynamicFrom;
        signedNarrow[1] = -7;
        signedDynamicTo = signedNarrow;
        return (dynamicTo.length, dynamicTo[0], dynamicTo[1], signedDynamicTo[1], signedDynamicTo[69]);
    }

    function selfCopy() external returns (uint256, uint256) {
        selfArray[0] = 1; selfArray[2] = 3;
        selfArray = selfArray;
        return (selfArray[0], selfArray[2]);
    }
}
