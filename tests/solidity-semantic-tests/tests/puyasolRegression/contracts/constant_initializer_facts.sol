// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A constant's initializer runs wherever the constant is read. Each contract reads, in one way, a constant whose
// initializer is an ABI encoding, and then allocates an array. Under solc's legacy pipeline abi.encodeWithSignature
// with a signature that is no literal leaves a copy of the signature above the free-memory pointer, where the array
// is allocated next (`new` clears it), and a packed encoding advances the pointer by its exact size, so the words
// of the array start at an offset that is no multiple of 32.

string constant FILE_SIGNATURE = "transferFrom(address,address,uint256)";
string constant FILE_ARGUMENT = "abc";
bytes constant FILE_DATA = abi.encodeWithSignature(FILE_SIGNATURE, FILE_ARGUMENT);

library ConstantLibrary {
    string internal constant SIGNATURE = "transferFrom(address,address,uint256)";
    string internal constant ARGUMENT = "abc";
    bytes internal constant DATA = abi.encodeWithSignature(SIGNATURE, ARGUMENT);
}

abstract contract ConstantBase {
    string internal constant SIGNATURE = "transferFrom(address,address,uint256)";
    string internal constant ARGUMENT = "abc";
    bytes internal constant DATA = abi.encodeWithSignature(SIGNATURE, ARGUMENT);
    bytes internal constant PACKED = abi.encodePacked(SIGNATURE, ARGUMENT);
}

// The encodings written in the body: what the constants below must behave as.
contract EncodingInBody is ConstantBase {
    function g(uint256 n) external pure returns (uint256) {
        bytes memory d = abi.encodeWithSignature(SIGNATURE, ARGUMENT);
        uint256[] memory a = new uint256[](n);
        return a[0] + d.length;
    }

    function span(uint256 n) external pure returns (uint256 sum) {
        bytes memory d = abi.encodePacked(SIGNATURE, ARGUMENT);
        uint256[] memory a = new uint256[](n);
        for (uint256 i = 108; i < 126; i++) {
            a[i] = i;
            sum += a[i];
        }
        sum += d.length;
    }
}

contract OwnConstant {
    string constant SIGNATURE = "transferFrom(address,address,uint256)";
    string constant ARGUMENT = "abc";
    bytes constant DATA = abi.encodeWithSignature(SIGNATURE, ARGUMENT);

    function g(uint256 n) external pure returns (uint256) {
        bytes memory d = DATA;
        uint256[] memory a = new uint256[](n);
        return a[0] + d.length;
    }
}

contract BaseConstantByName is ConstantBase {
    function g(uint256 n) external pure returns (uint256) {
        bytes memory d = ConstantBase.DATA;
        uint256[] memory a = new uint256[](n);
        return a[0] + d.length;
    }
}

contract LibraryConstant {
    function g(uint256 n) external pure returns (uint256) {
        bytes memory d = ConstantLibrary.DATA;
        uint256[] memory a = new uint256[](n);
        return a[0] + d.length;
    }
}

contract FileConstant {
    function g(uint256 n) external pure returns (uint256) {
        bytes memory d = FILE_DATA;
        uint256[] memory a = new uint256[](n);
        return a[0] + d.length;
    }
}

contract ConstantOfConstant is ConstantBase {
    bytes constant COPY = DATA;

    function g(uint256 n) external pure returns (uint256) {
        bytes memory d = COPY;
        uint256[] memory a = new uint256[](n);
        return a[0] + d.length;
    }
}

contract HashOfConstant is ConstantBase {
    bytes constant COPY = DATA;
    bytes32 constant HASH = keccak256(COPY);

    function g(uint256 n) external pure returns (uint256) {
        bytes32 h = HASH;
        uint256[] memory a = new uint256[](n);
        return a[0] + uint256(h) % 1000;
    }
}

contract ConstantTwice is ConstantBase {
    function g(uint256 n) external pure returns (uint256) {
        bytes memory d = DATA;
        bytes memory e = DATA;
        uint256[] memory a = new uint256[](n);
        return a[0] + d.length + e.length;
    }
}

contract PackedConstant is ConstantBase {
    function g(uint256 n) external pure returns (uint256) {
        bytes memory d = PACKED;
        uint256[] memory a = new uint256[](n);
        return a[0] + d.length;
    }

    // Words of an array that starts at an offset that is no multiple of 32 and spans a 4,096-byte boundary.
    function span(uint256 n) external pure returns (uint256 sum) {
        bytes memory d = PACKED;
        uint256[] memory a = new uint256[](n);
        for (uint256 i = 108; i < 126; i++) {
            a[i] = i;
            sum += a[i];
        }
        sum += d.length;
    }
}

contract ConstantInModifierArgument is ConstantBase {
    modifier nonEmpty(bytes memory d) {
        require(d.length != 0);
        _;
    }

    function g(uint256 n) external pure nonEmpty(DATA) returns (uint256) {
        uint256[] memory a = new uint256[](n);
        return a[0] + n;
    }
}

contract ConstantInInternalCall is ConstantBase {
    function size() internal pure returns (uint256) {
        bytes memory d = DATA;
        return d.length;
    }

    function g(uint256 n) external pure returns (uint256) {
        uint256 l = size();
        uint256[] memory a = new uint256[](n);
        return a[0] + l;
    }
}

contract ConstantInInitializer is ConstantBase {
    // Legacy evaluates the right operand first: the encoding, then the array.
    uint256 public seen = (new uint256[](1))[0] + DATA.length;
}
