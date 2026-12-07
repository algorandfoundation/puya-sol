// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// A reference-typed operand is read after the last sibling argument that runs code.
interface IPeer { function take(string memory s, uint256 v) external pure returns (bytes memory); }

contract Peer is IPeer {
    function take(string memory s, uint256 v) external pure returns (bytes memory) { return abi.encode(s, v); }
}

contract RefOrder {
    event E(string s, uint256 v);
    error Err(string s, uint256 v);
    struct P { string s; uint256 v; }
    string[] keep;

    function h(string memory s) internal pure returns (uint256) { bytes(s)[0] = "X"; return 1; }
    function g(string memory s, uint256 v) internal pure returns (bytes memory) { return abi.encode(s, v); }
    function first(bytes memory enc) internal pure returns (bytes1) {
        (string memory s, ) = abi.decode(enc, (string, uint256));
        return bytes(s)[0];
    }

    function viaEvent() external returns (uint256) { string memory s = "abc"; emit E(s, h(s)); return 1; }
    function viaTuple() external pure returns (string memory, uint256) { string memory s = "abc"; return (s, h(s)); }
    function viaError() external pure { string memory s = "abc"; revert Err(s, h(s)); }
    function viaAbiEncode() external pure returns (bytes1) { string memory s = "abc"; return first(abi.encode(s, h(s))); }
    function viaInternal() external pure returns (bytes1) { string memory s = "abc"; return first(g(s, h(s))); }
    function viaExternal(IPeer peer) external view returns (bytes1) { string memory s = "abc"; return first(peer.take(s, h(s))); }
    function viaStruct() external pure returns (bytes1) { string memory s = "abc"; P memory p = P(s, h(s)); return bytes(p.s)[0]; }
    function viaStoragePush() external returns (bytes1) { string memory s = "abc"; keep.push(s); h(s); return bytes(keep[0])[0]; }

    // The same policy for a storage reference beside a call that writes it.
    struct S { uint256 a; uint256 b; }
    S st;
    event ES(S s, uint256 v);
    error ErrS(S s, uint256 v);
    function bump() internal returns (uint256) { st.a = 7; return 1; }
    function viaEventStorage() external returns (uint256) { st.a = 1; emit ES(st, bump()); return 1; }
    function viaErrorStorage() external { st.a = 1; revert ErrS(st, bump()); }
    function viaTupleStorage() external returns (S memory, uint256) { st.a = 1; return (st, bump()); }
    function viaAbiEncodeStorage() external returns (uint256) {
        st.a = 1;
        (S memory c, ) = abi.decode(abi.encode(st, bump()), (S, uint256));
        return c.a;
    }
    function viaExternalStorage(IPeerS peer) external returns (uint256) { st.a = 1; return peer.takeS(st, bump()); }
    // An internal call converts a storage argument when it is evaluated: the copy precedes the later call.
    function viaInternalStorage() external returns (uint256) { st.a = 1; return gS(st, bump()); }
    function gS(S memory c, uint256 v) internal pure returns (uint256) { return c.a + v; }
}

interface IPeerS { function takeS(RefOrder.S memory s, uint256 v) external pure returns (uint256); }

contract PeerS is IPeerS {
    function takeS(RefOrder.S memory s, uint256 v) external pure returns (uint256) { return s.a + v; }
}
