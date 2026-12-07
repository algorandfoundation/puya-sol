// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// ARC4 profile: low-level calls whose data names the callee keep full accounts.
contract AccountTarget {
    mapping(address => uint256) public balanceOf;
    function h(address a) external pure returns (address) { return a; }
    function mint(address to, uint256 v) external { balanceOf[to] += v; }
    function who() external view returns (address) { return msg.sender; }
    function pair(address a, uint8 b) external pure returns (uint8, address) { return (b, a); }
    struct Grant { address who; uint256 n; }
    function credit(Grant calldata g) external { balanceOf[g.who] += g.n; }
}

contract AccountCaller {
    AccountTarget k;
    constructor() { k = new AccountTarget(); }
    function s1() public returns (bool, bool) {
        address me = msg.sender;
        (bool ok, bytes memory r) = address(k).call(abi.encodeCall(AccountTarget.h, (me)));
        require(ok);
        address back = abi.decode(r, (address));
        return (back == me, k.h(me) == me);
    }
    function s2() public returns (uint256) {
        address me = msg.sender;
        (bool ok, ) = address(k).call(abi.encodeCall(AccountTarget.mint, (me, 5)));
        require(ok);
        return k.balanceOf(me);
    }
    function s3() public returns (bool) {
        (bool ok, bytes memory r) = address(k).call(abi.encodeCall(AccountTarget.who, ()));
        require(ok);
        return abi.decode(r, (address)) == address(this);
    }
    function s4() public returns (uint256) {
        address me = msg.sender;
        (bool ok, ) = address(k).call(abi.encodeWithSelector(AccountTarget.mint.selector, me, uint8(7)));
        require(ok);
        return k.balanceOf(me);
    }
    function s5() public returns (bool, uint256) {
        (bool ok, bytes memory r) = address(k).call(abi.encodeCall(AccountTarget.pair, (msg.sender, 9)));
        require(ok);
        (uint8 b, address a) = abi.decode(r, (uint8, address));
        return (a == msg.sender, b);
    }
    function s7() public returns (uint256) {
        uint256 fmp;
        assembly { fmp := mload(0x40) }
        AccountTarget.Grant memory g = AccountTarget.Grant(msg.sender, 30);
        (bool ok, ) = address(k).call(abi.encodeCall(AccountTarget.credit, (g)));
        require(ok);
        return k.balanceOf(msg.sender);
    }
    function raw() public returns (bytes memory r) {
        (, r) = address(k).call(abi.encodeCall(AccountTarget.h, (address(0xA11CE))));
    }
}

contract AccountSelf {
    mapping(address => uint256) public seen;
    function note(address a) external { seen[a] += 1; }
    function s6() public returns (uint256) {
        (bool ok, ) = address(this).call(abi.encodeCall(this.note, (msg.sender)));
        require(ok);
        (ok, ) = address(this).call(abi.encodeWithSignature("note(address)", msg.sender));
        require(ok);
        return seen[msg.sender];
    }
}

// YulAddressCleanup (EVM profile): an address written by Yul is cleaned to 160 bits at Solidity uses
// (the abi.encodePacked(address) half is evm/packed_address_cleanup.sol).
contract YulAddressCleanup {
    function dirtyAddr() public pure returns (bool) { address a; assembly { a := not(0) } return a == address(type(uint160).max); }
    function dirtyReturn() public pure returns (address a) { assembly { a := not(0) } }
    function dirtyEncode() public pure returns (bytes memory) { address a; assembly { a := not(0) } return abi.encode(a); }
    function dirtyYulRead() public pure returns (uint256 r, bool eq) {
        address a;
        assembly { a := not(0) }
        eq = a == address(type(uint160).max);
        assembly { r := a }
    }
}

// WordMemoryAccounts (ARC4 profile): word-geometry memory keeps whole accounts.
contract WordMemoryAccounts {
    struct P { address who; uint256 n; }
    function fmp() private pure returns (uint256 p) { assembly { p := mload(0x40) } }
    function arr() public view returns (bool) {
        fmp();
        address[] memory a = new address[](1);
        a[0] = msg.sender;
        return a[0] == msg.sender;
    }
    function field() public view returns (bool) {
        fmp();
        P memory p = P(msg.sender, 1);
        return p.who == msg.sender;
    }
    function list() public view returns (address[] memory a) {
        fmp();
        a = new address[](2);
        a[0] = msg.sender;
        a[1] = address(this);
    }
    function encoded() public view returns (bytes memory) {
        fmp();
        address[] memory a = new address[](1);
        a[0] = msg.sender;
        return abi.encode(a);
    }
    function yulSees() public view returns (uint256 w) {
        fmp();
        address[] memory a = new address[](1);
        a[0] = msg.sender;
        assembly { w := mload(add(a, 32)) }
    }
}
