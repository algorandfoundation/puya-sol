// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// One value per application identity. `address(this)`, `this`,
// stored contract values and an application msg.sender all name the app the
// same way.

contract IdSelf {
    mapping(address => uint256) public bal;
    address public me;
    constructor() { me = address(this); }
    function a1() public view returns (bool, bool) { IdSelf self = this; address x = address(self); address y = address(this); return (x == y, keccak256(abi.encode(x)) == keccak256(abi.encode(y))); }
    function a2() public returns (uint256) { IdSelf self = this; bal[address(this)] = 9; return bal[address(self)]; }
    function a3() public view returns (address, address) { IdSelf self = this; return (address(this), address(self)); }
    function a4() public view returns (bool) { address[] memory xs = new address[](1); xs[0] = address(this); IdSelf self = this; return xs[0] == address(self); }
    function fnAddr() public view returns (bool) { return this.a4.address == address(this); }
    function yulSelf() public view returns (bool) { address a; assembly { a := address() } return a == address(this); }
    function stored() public view returns (bool) { return me == address(this); }
}

contract IdToken {
    mapping(address => uint256) public balanceOf;
    constructor() { balanceOf[msg.sender] = 100; }
    function transfer(address to, uint256 v) external returns (bool) { balanceOf[msg.sender] -= v; balanceOf[to] += v; return true; }
}

contract IdHolder {
    IdToken t;
    constructor(IdToken t_) { t = t_; }
    function mine() external view returns (uint256) { return t.balanceOf(address(this)); }
    function pay(address to, uint256 v) external { t.transfer(to, v); }
}

contract IdMain {
    IdToken t; IdHolder p;
    constructor() { t = new IdToken(); p = new IdHolder(t); }
    function step1() public returns (uint256, uint256) { t.transfer(address(p), 5); return (t.balanceOf(address(p)), t.balanceOf(address(this))); }
    function step2() public view returns (uint256) { return p.mine(); }
    function step3() public returns (uint256) { p.pay(address(this), 2); return t.balanceOf(address(this)); }
}

contract IdK {
    function addr() external view returns (address) { return address(this); }
    function echo(address a) external pure returns (address) { return a; }
    function boom(uint256 x) external pure returns (uint256) { return x + 1; }
    function isSelf(address a) external view returns (bool) { return a == address(this); }
}

contract IdCmp {
    IdK k; mapping(address => uint256) bal;
    constructor() { k = new IdK(); }
    function cmp1() public view returns (bool, bool) { address a = k.addr(); return (a == address(k), address(k) == a); }
    function cmp2() public view returns (bool) { return k.echo(address(k)) == address(k); }
    function cmp3() public view returns (bool) { return k.isSelf(address(k)); }
    function callVia() public view returns (uint256) { return IdK(k.addr()).boom(1); }
    function mapKey() public returns (uint256) { bal[address(k)] = 5; return bal[k.addr()]; }
    function selfCmp() public view returns (bool, bool) { return (k.echo(address(this)) == address(this), k.isSelf(address(this))); }
    function hashKey() public view returns (bool) { return keccak256(abi.encode(address(k))) == keccak256(abi.encode(k.addr())); }
    function arr() public view returns (bool) { address[] memory xs = new address[](1); xs[0] = address(k); return xs[0] == k.addr(); }
}

// CCTP replaceMessage compares msg.sender with an address decoded from a
// bytes32 word; also a pinned msg.sender and a msg.sender mapping key.
contract IdRecv {
    mapping(address => uint256) public credits;
    function byWord(bytes32 s) external view returns (bool) { return msg.sender == address(uint160(uint256(s))); }
    function pinned(address expected) external view returns (bool) { address s = msg.sender; return s == expected; }
    function credit() external { credits[msg.sender] += 1; }
}

contract IdSend {
    IdRecv r;
    constructor() { r = new IdRecv(); }
    function viaWord() public view returns (bool) { return r.byWord(bytes32(abi.encode(address(this)))); }
    function viaPinned() public view returns (bool) { return r.pinned(address(this)); }
    function viaCredit() public returns (uint256) { r.credit(); return r.credits(address(this)); }
}

// A call made from inside a self-call frame (a delegate copy sending as this
// app) names this app as msg.sender too.
contract IdLedger {
    mapping(address => uint256) public hits;
    function hit() external { hits[msg.sender] += 1; }
}

contract IdFramed {
    IdLedger l;
    constructor() { l = new IdLedger(); }
    function inner() external { l.hit(); }
    function run() public returns (uint256, uint256) { l.hit(); this.inner(); return (l.hits(address(this)), l.hits(address(l))); }
}
