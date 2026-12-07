// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// --events evm: each emit logs solc's topics, then the ABI data, as one AVM log.
contract EventsEvm {
    struct P { uint64 a; bool b; }
    event Mixed(uint256 indexed id, address indexed who, string indexed tag, int8 delta, string note, uint256[] list);
    event Shapes(uint256[] indexed ids, P indexed point, bytes data) anonymous;
    event Empty();

    function mixed(uint256 id, address who) external {
        uint256[] memory list = new uint256[](2);
        list[0] = 7;
        list[1] = 9;
        emit Mixed(id, who, "tag", -3, "hello", list);
    }

    function shapes() external {
        uint256[] memory ids = new uint256[](3);
        ids[0] = 1;
        ids[1] = 2;
        ids[2] = 3;
        emit Shapes(ids, P(5, true), hex"0102");
    }

    function empty() external { emit Empty(); }
}
