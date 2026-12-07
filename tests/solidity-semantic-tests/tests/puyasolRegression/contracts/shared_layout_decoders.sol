// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Structs of the same ABI layout share one outlined EVM ABI decoder (the
// first decoded owns it; the others reinterpret its bytes). Addresses are
// validated through one outlined padding check; msg.data is one helper.
contract SharedLayoutDecoders {
    struct Supply { address spoke; uint256 reserveId; uint256 amount; address onBehalfOf; uint256 nonce; }
    struct Withdraw { address spoke; uint256 reserveId; uint256 amount; address onBehalfOf; uint256 nonce; }
    struct Flagged { address spoke; uint256 reserveId; bool flag; address onBehalfOf; uint256 nonce; }

    function supply(Supply calldata s) external pure returns (address, uint256, uint256, address, uint256) {
        return (s.spoke, s.reserveId, s.amount, s.onBehalfOf, s.nonce);
    }
    function withdraw(Withdraw calldata w) external pure returns (address, uint256, uint256, address, uint256) {
        return (w.spoke, w.reserveId, w.amount, w.onBehalfOf, w.nonce);
    }
    function flagged(Flagged calldata f) external pure returns (address, uint256, bool, address, uint256) {
        return (f.spoke, f.reserveId, f.flag, f.onBehalfOf, f.nonce);
    }
    function both(Supply calldata s, Withdraw calldata w) external pure returns (uint256) {
        return s.amount * 1000 + w.amount;
    }
    function decodeBoth(bytes calldata a, bytes calldata b) external pure returns (uint256, address) {
        Supply memory s = abi.decode(a, (Supply));
        Withdraw memory w = abi.decode(b, (Withdraw));
        return (s.amount + w.amount, w.onBehalfOf);
    }
    function data() external pure returns (bytes memory) { return msg.data; }
    // an unused address still has its padding checked where solc checks it
    struct Pair { address a; uint256 x; }
    function unusedArg(address, uint256 x) external pure returns (uint256) { return x; }
    function unusedField(Pair calldata p) external pure returns (uint256) { return p.x; }
    function unusedMemField(Pair memory p) external pure returns (uint256) { return p.x; }
}
