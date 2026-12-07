// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// `data.push()` on storage bytes as the destination of a compound assignment, a delete and a tuple assignment:
// the byte the push adds.
contract BytesPushDestinations {
    bytes data;
    string text;
    uint256 calls;

    function start(uint256 n) internal { delete data; for (uint256 i = 0; i < n; i++) data.push(bytes1(uint8(0x10 + i))); }
    function orPush(uint256 n) external returns (bytes memory) { start(n); data.push() |= 0x05; return data; }
    function andPush(uint256 n) external returns (bytes memory) { start(n); data.push() &= 0x05; return data; }
    function xorPush(uint256 n) external returns (bytes memory) { start(n); data.push() ^= 0xff; return data; }
    function shlPush(uint256 n) external returns (bytes memory) { start(n); data.push() <<= 1; return data; }
    function shrPush(uint256 n) external returns (bytes memory) { start(n); data.push() >>= 1; return data; }
    function deletePush(uint256 n) external returns (bytes memory) { start(n); delete data.push(); return data; }
    function tuplePush(uint256 n) external returns (bytes memory, uint256 x) {
        start(n); (data.push(), x) = (bytes1(0x07), 9); return (data, x);
    }
    function valueOf(uint256 n) external returns (bytes memory, bytes1 b) { start(n); b = (data.push() |= 0x05); return (data, b); }
    function twice(uint256 n) external returns (bytes memory) { start(n); data.push() |= 0x01; data.push() |= 0x02; return data; }
    function fromElement(uint256 n) external returns (bytes memory) { start(n); data.push() |= data[0]; return data; }
    function pushes() internal returns (bytes1) { calls++; data.push(0x77); return 0x01; }
    function fromCall(uint256 n) external returns (bytes memory, uint256) { start(n); data.push() |= pushes(); return (data, calls); }
    function castPush() external returns (string memory) { text = "ab"; bytes(text).push() |= 0x41; return text; }
}
