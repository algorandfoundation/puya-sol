// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// send and transfer take effect where they stand in an expression: in tuple assignments and returns, call arguments,
// conditionals, short circuits, array literals, declarations and sums, with the balance read after them.
contract TransferEffectOrder {
    function fund() external payable {}
    function tupleOrder(address payable a) external returns (uint256) {
        uint256 b0 = address(this).balance; bool ok; uint256 b1;
        (ok, b1) = (a.send(200000), address(this).balance);
        return b0 - b1;
    }
    function returnOrder(address payable a) external returns (bool, uint256) {
        return (a.send(200000), address(this).balance % 1000000);
    }
    function pick(bool, uint256 b) internal pure returns (uint256) { return b; }
    function argOrder(address payable a) external returns (uint256) {
        uint256 b0 = address(this).balance;
        return b0 - pick(a.send(200000), address(this).balance);
    }
    function condOrder(address payable a) external returns (uint256) {
        uint256 b0 = address(this).balance;
        return a.send(200000) ? b0 - address(this).balance : 7;
    }
    function andOrder(address payable a) external returns (bool) {
        uint256 b0 = address(this).balance;
        return a.send(200000) && (b0 - address(this).balance == 200000);
    }
    function arrOrder(address payable a) external returns (uint256) {
        uint256 b0 = address(this).balance;
        uint256[2] memory x = [a.send(200000) ? uint256(1) : 0, address(this).balance];
        return b0 - x[1];
    }
    function stmtThenRead(address payable a) external returns (uint256) {
        uint256 b0 = address(this).balance;
        bool ok = a.send(200000); ok;
        return b0 - address(this).balance;
    }
    event E(bool ok, uint256 d);
    function declOrder(address payable a) external returns (uint256) {
        uint256 b0 = address(this).balance;
        (bool ok, uint256 b1) = (a.send(200000), address(this).balance); ok;
        return b0 - b1;
    }
    function addOrder(address payable a) external returns (uint256) {
        uint256 b0 = address(this).balance;
        // left operand sends, right operand reads the balance
        return (a.send(200000) ? 0 : 1) + (b0 - address(this).balance);
    }
    function transferThenRead(address payable a) external returns (uint256) {
        uint256 b0 = address(this).balance;
        a.transfer(200000);
        return b0 - address(this).balance;
    }
}
