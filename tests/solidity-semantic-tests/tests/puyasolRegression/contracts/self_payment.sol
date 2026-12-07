// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Paying this contract runs its receive() (else fallback()); a value
// above the balance fails the CALL (transfer reverts, send returns false).
// Bodies stay within EVM's 2300-gas stipend (no storage writes).
contract SelfPay {
    uint256 public hits;
    constructor() payable {}
    receive() external payable {}
    function viaTransfer(uint256 extra) external { payable(address(this)).transfer(address(this).balance + extra); hits += 10; }
    function viaSend(uint256 extra) external returns (bool ok) {
        ok = payable(address(this)).send(address(this).balance + extra);
        hits += 100;
    }
}

contract SelfPayFallback {
    uint256 public hits;
    fallback() external payable {}
    function viaTransfer() external { payable(address(this)).transfer(0); hits += 10; }
}

contract SelfPayReverting {
    uint256 public hits;
    receive() external payable { revert("no"); }
    function viaTransfer() external { payable(address(this)).transfer(0); hits += 10; }
}

// During construction this contract has no code: the payment just succeeds.
contract SelfPayInit {
    uint256 public hits;
    constructor() payable { payable(address(this)).transfer(0); hits = 1; }
    receive() external payable {}
}

// No public function, receive or fallback: every call reverts.
contract CtorOnly {
    uint256 internal x;
    constructor() { x = 1; }
}

contract Payer {
    receive() external payable {}
    function viaTransfer(address payable c, uint256 amount) external returns (bool) { c.transfer(amount); return true; }
    function viaSend(address payable c, uint256 amount) external returns (bool) { return c.send(amount); }
    function viaCall(address c, uint256 amount) external returns (bool ok) { (ok,) = c.call{value: amount}(""); }
    function viaCallData(address c) external returns (bool ok) { (ok,) = c.call(hex"deadbeef"); }
}

contract NoCode {}
