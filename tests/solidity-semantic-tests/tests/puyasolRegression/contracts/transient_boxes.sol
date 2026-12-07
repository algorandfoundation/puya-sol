// SPDX-License-Identifier: MIT
pragma solidity >=0.8.28;

contract TransientPacked {
    bool transient flag;
    uint8 transient small;
    int16 transient signedVal;
    uint256 transient wide;
    address transient who; // alone in its slot (an ARC4 address is 32 bytes)

    modifier marks() { wide = 7; _; }

    function setAll() external marks returns (bool, uint8, bool, int16, uint256) {
        flag = true;
        small = 200;
        who = msg.sender;
        signedVal = -3;
        _bump();
        return (flag, small, who == msg.sender, signedVal, wide);
    }

    function _bump() internal { wide += 1; }

    function readAll() external view returns (bool, uint8, bool, int16, uint256) {
        return (flag, small, who == address(0), signedVal, wide);
    }

    function leaveSet() external { wide = 5; }

    function setAndClear() external { wide = 5; wide = 0; }

    function keccakSlot(uint256 k, uint256 v) external returns (uint256 r) {
        assembly {
            mstore(0, k)
            mstore(32, 1)
            let s := keccak256(0, 64)
            tstore(s, v)
            r := tload(s)
        }
    }
}

contract TransientSelfCall {
    uint256 transient t;
    bool transient locked;

    modifier nonReentrant() {
        require(!locked, "reentrant");
        locked = true;
        _;
        locked = false;
    }

    function viaCopy() external returns (uint256 seen, uint256 afterWrite) {
        t = 5;
        seen = this.readT();
        this.writeT(9);
        afterWrite = t;
    }

    function readT() external view returns (uint256) { return t; }

    function writeT(uint256 v) external { t = v; }

    function outer() external nonReentrant { this.inner(); }

    function inner() external nonReentrant {}
}
