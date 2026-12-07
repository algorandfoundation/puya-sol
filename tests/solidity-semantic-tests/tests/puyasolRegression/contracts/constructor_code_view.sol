// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Code metadata of self read by an internal function the constructor calls.
contract CtorCodeMeta {
    bytes32 public h;
    uint256 public n;
    bytes32 public hDirect;
    uint256 public nDirect;
    constructor() {
        h = selfHash();
        n = selfCode().length;
        hDirect = address(this).codehash;
        nDirect = address(this).code.length;
    }
    function selfHash() internal view returns (bytes32) { return address(this).codehash; }
    function selfCode() internal view returns (bytes memory) { return address(this).code; }
    function nowLen() external view returns (uint256) { return selfCode().length > 0 ? 1 : 0; }
    function nowHashed() external view returns (bool) { return selfHash() != keccak256(""); }
}

// msg.data / msg.sig in a modifier or internal function the constructor runs.
contract CtorData {
    uint public lenInCtor; bytes4 public sigInCtor; uint public lenDirect; bytes32 public hashInCtor;
    modifier rec() { lenInCtor = msg.data.length; _; }
    constructor(uint x) rec { sigInCtor = msgSig(); lenDirect = msg.data.length + x * 0; hashInCtor = keccak256(msg.data); }
    function msgSig() internal pure returns (bytes4) { return msg.sig; }
    function sigNow() external pure returns (bool) { return msgSig() != bytes4(0); }
    function lenNow(uint) external pure returns (uint) { return msg.data.length; }
}
