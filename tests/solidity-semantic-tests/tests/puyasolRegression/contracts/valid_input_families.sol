// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

/// The families of the six inputs of valid_inputs_that_failed.sol.
/// - A member's base decides what it is, not its name: a library may declare functions called like the members
///   of arrays, addresses, function values and `abi`.
/// - A function that is named and not called has no value, whatever kind it is: its statement does nothing.
/// - Encodings of nothing are empty.
library BuiltinNames {
    function length(uint256 a) internal pure returns (uint256) { return a + 1; }
    function push(uint256 a) internal pure returns (uint256) { return a + 2; }
    function pop(uint256 a) internal pure returns (uint256) { return a + 3; }
    function selector(uint256 a) internal pure returns (uint256) { return a + 4; }
    function balance(uint256 a) internal pure returns (uint256) { return a + 5; }
    function code(uint256 a) internal pure returns (uint256) { return a + 6; }
    function transfer(uint256 a) internal pure returns (uint256) { return a + 7; }
    function send(uint256 a) internal pure returns (uint256) { return a + 8; }
    function call(uint256 a) internal pure returns (uint256) { return a + 9; }
    function concat(uint256 a) internal pure returns (uint256) { return a + 10; }
    function encode(uint256 a) internal pure returns (uint256) { return a + 11; }
    function decode(uint256 a) internal pure returns (uint256) { return a + 12; }
    function value(uint256 a) internal pure returns (uint256) { return a + 13; }
    function wrap(uint256 a) internal pure returns (uint256) { return a + 14; }
    function unwrap(uint256 a) internal pure returns (uint256) { return a + 15; }
}

contract FamiliesChild {}

contract ValidInputFamilies {
    using BuiltinNames for uint256;
    uint256[] arr;

    function f() external pure returns (uint256) { return 1; }

    function names(uint256 x) external pure returns (uint256 sum) {
        function(uint256) pure returns (uint256) g;
        g = BuiltinNames.length; sum += g(x) + BuiltinNames.length(x) + x.length();
        g = BuiltinNames.push; sum += g(x) + BuiltinNames.push(x) + x.push();
        g = BuiltinNames.pop; sum += g(x) + BuiltinNames.pop(x) + x.pop();
        g = BuiltinNames.selector; sum += g(x) + BuiltinNames.selector(x) + x.selector();
        g = BuiltinNames.balance; sum += g(x) + BuiltinNames.balance(x) + x.balance();
        g = BuiltinNames.code; sum += g(x) + BuiltinNames.code(x) + x.code();
        g = BuiltinNames.transfer; sum += g(x) + BuiltinNames.transfer(x) + x.transfer();
        g = BuiltinNames.send; sum += g(x) + BuiltinNames.send(x) + x.send();
        g = BuiltinNames.call; sum += g(x) + BuiltinNames.call(x) + x.call();
        g = BuiltinNames.concat; sum += g(x) + BuiltinNames.concat(x) + x.concat();
        g = BuiltinNames.encode; sum += g(x) + BuiltinNames.encode(x) + x.encode();
        g = BuiltinNames.decode; sum += g(x) + BuiltinNames.decode(x) + x.decode();
        g = BuiltinNames.value; sum += g(x) + BuiltinNames.value(x) + x.value();
        g = BuiltinNames.wrap; sum += g(x) + BuiltinNames.wrap(x) + x.wrap();
        g = BuiltinNames.unwrap; sum += g(x) + BuiltinNames.unwrap(x) + x.unwrap();
    }

    function namedNotCalled(uint256 x) external returns (uint256) {
        arr.push(4);
        x.length;
        arr.pop;
        bytes.concat;
        string.concat;
        abi.encode;
        abi.decode;
        new FamiliesChild;
        type(FamiliesChild);
        keccak256;
        this.f;
        BuiltinNames.push;
        msg.sender.call;
        payable(msg.sender).transfer;
        payable(msg.sender).send;
        gasleft;
        blockhash;
        return arr.length * 100 + x.length();
    }

    function encodingsOfNothing() external pure returns (uint256) {
        return abi.encodeWithSelector(0x12345678).length * 10000 + abi.encode().length * 1000
            + abi.encodePacked().length * 100 + bytes.concat().length * 10 + bytes(string.concat()).length;
    }
}
