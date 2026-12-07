// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Loops whose condition reads storage that the body, a call, assembly or a storage reference changes: each round
// of the condition must see what the round before it stored.
contract StorageReadsInLoopConditions {
    struct Pair { uint256 a; uint256 b; }

    uint256 counter;
    uint128 low;
    uint128 high;
    uint256[] list;
    mapping(uint256 => uint256) table;
    Pair pair;
    uint256[3] words;

    function reset() internal {
        counter = 0; low = 0; high = 0; delete list; pair = Pair(0, 0); table[1] = 0; table[2] = 0;
        words[0] = 0; words[1] = 0; words[2] = 0;
    }
    function bump() internal returns (uint256) { counter += 1; return counter; }
    function current() internal view returns (uint256) { return counter; }

    function whileCounter(uint256 n) external returns (uint256 r) {
        reset(); while (counter < n) { counter += 1; r++; } r = r * 1000 + counter;
    }
    function readAround(uint256 n) external returns (uint256 r) {
        reset(); counter = 3; uint256 before = counter;
        while (counter < n) { r += counter; counter = counter + 2; }
        r = r * 1000 + before * 100 + counter;
    }
    function forCounter(uint256 n) external returns (uint256 r) {
        reset(); for (counter = 1; counter < n; counter *= 2) r += counter; r = r * 1000 + counter;
    }
    function doWhile(uint256 n) external returns (uint256 r) {
        reset(); do { counter += 3; r++; } while (counter < n); r = r * 1000 + counter;
    }
    function twiceInCondition(uint256 n) external returns (uint256 r) {
        reset(); while (counter < n && counter * counter < 50) { counter++; r += 1; } r = r * 1000 + counter;
    }
    function packedFields(uint256 n) external returns (uint256 r) {
        reset(); while (low < n) { high += 2; low += 1; r += high; } r = r * 10000 + uint256(high) * 100 + low;
    }
    function packedBoth(uint256 n) external returns (uint256 r) {
        reset(); while (uint256(low) + high < n) { if (low <= high) low += 3; else high += 2; r++; }
        r = r * 10000 + uint256(high) * 100 + low;
    }
    function pushUntil(uint256 n) external returns (uint256 r) {
        reset(); while (list.length < n) { list.push(list.length * 2); }
        for (uint256 i = 0; i < list.length; i++) r += list[i];
        r = r * 100 + list.length;
    }
    function popWhile(uint256 n) external returns (uint256 r) {
        reset(); for (uint256 i = 0; i < n; i++) list.push(i + 1);
        while (list.length > 0 && list[list.length - 1] > 2) { r += list[list.length - 1]; list.pop(); }
        r = r * 100 + list.length;
    }
    function mappingCondition(uint256 n) external returns (uint256 r) {
        reset(); while (table[1] < n) { table[1] += 2; table[2] += table[1]; r++; } r = r * 10000 + table[2];
    }
    function structCondition(uint256 n) external returns (uint256 r) {
        reset(); while (pair.a + pair.b < n) { pair.a += 1; pair.b = pair.a * 2; r++; }
        r = r * 10000 + pair.a * 100 + pair.b;
    }
    function nested(uint256 n) external returns (uint256 r) {
        reset(); while (counter < n) { counter++; uint256 j = 0; while (j < counter) { j++; r++; } }
        r = r * 100 + counter;
    }
    function nestedStorage(uint256 n) external returns (uint256 r) {
        reset(); while (counter < n) { counter++; words[0] = 0; while (words[0] < counter) { words[0] += 1; r++; } }
        r = r * 100 + words[0];
    }
    function breakContinue(uint256 n) external returns (uint256 r) {
        reset();
        while (counter < n) { counter++; if (counter % 2 == 0) continue; if (counter > 7) break; r += counter; }
        r = r * 100 + counter;
    }
    function callInCondition(uint256 n) external returns (uint256 r) {
        reset(); while (bump() < n) { r += counter; } r = r * 100 + counter;
    }
    function viewInCondition(uint256 n) external returns (uint256 r) {
        reset(); while (current() < n) { counter += 2; r++; } r = r * 100 + counter;
    }
    function shortCircuit(uint256 n) external returns (uint256 r) {
        reset(); while (counter < n || words[1] < 2) { counter++; if (counter >= n) words[1] += 1; r++; }
        r = r * 100 + words[1];
    }
    function ternaryCondition(uint256 n) external returns (uint256 r) {
        reset(); while ((counter % 2 == 0 ? counter : counter + 1) < n) { counter += 1; r++; } r = r * 100 + counter;
    }
    function assemblyWord(uint256 n) external returns (uint256 r) {
        reset(); while (counter < n) { assembly { sstore(counter.slot, add(sload(counter.slot), 1)) } r++; }
        r = r * 100 + counter;
    }
    function assemblyCondition(uint256 n) external returns (uint256 r) {
        reset();
        assembly { for {} lt(sload(counter.slot), n) {} { sstore(counter.slot, add(sload(counter.slot), 2)) r := add(r, 1) } }
        r = r * 100 + counter;
    }
    function throughReference(uint256 n) external returns (uint256 r) {
        reset(); Pair storage p = pair; while (pair.a < n) { p.a += 2; r++; } r = r * 100 + pair.a;
    }
    function writtenByCall(uint256 n) external returns (uint256 r) {
        reset(); while (counter < n) { bump(); r++; } r = r * 100 + counter;
    }
    function assignInCondition(uint256 n) external returns (uint256 r) {
        reset(); uint256 seen; while ((seen = counter) < n) { counter = seen + 3; r++; } r = r * 100 + seen;
    }
    function incrementInCondition(uint256 n) external returns (uint256 r) {
        reset(); while (counter++ < n) { r += counter; } r = r * 100 + counter;
    }
    function preIncrementInCondition(uint256 n) external returns (uint256 r) {
        reset(); while (++counter < n) { r += counter; } r = r * 100 + counter;
    }
}
