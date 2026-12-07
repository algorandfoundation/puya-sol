// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract StubERC20 {
    uint8 internal constant __decimals = 18;
    uint256 internal __totalSupply;
    mapping(address => uint256) internal __balanceOf;
    mapping(address => mapping(address => uint256)) internal __allowance;
    mapping(address => mapping(address => bool)) public isApprovedForAll;

    event Transfer(address indexed from, address indexed to, uint256 value);
    event Approval(address indexed owner, address indexed spender, uint256 value);

    function name() external returns (string memory) {
        (bool scripted, bytes memory answer) = _scriptedAnswer();
        if (scripted) assembly { return(add(answer, 32), mload(answer)) }
        return "SP1Verifier";
    }
    function symbol() external returns (string memory) {
        (bool scripted, bytes memory answer) = _scriptedAnswer();
        if (scripted) assembly { return(add(answer, 32), mload(answer)) }
        return "STUB";
    }
    function decimals() external returns (uint8) {
        (bool scripted, bytes memory answer) = _scriptedAnswer();
        if (scripted) assembly { return(add(answer, 32), mload(answer)) }
        return __decimals;
    }
    function totalSupply() external returns (uint256) {
        (bool scripted, bytes memory answer) = _scriptedAnswer();
        if (scripted) assembly { return(add(answer, 32), mload(answer)) }
        return __totalSupply;
    }
    function balanceOf(address account) external returns (uint256) {
        (bool scripted, bytes memory answer) = _scriptedAnswer();
        if (scripted) assembly { return(add(answer, 32), mload(answer)) }
        return __balanceOf[account];
    }
    function allowance(address owner, address spender) external returns (uint256) {
        (bool scripted, bytes memory answer) = _scriptedAnswer();
        if (scripted) assembly { return(add(answer, 32), mload(answer)) }
        return __allowance[owner][spender];
    }

    function approve(address s, uint256 v) external returns (bool) {
        (bool scripted, bytes memory answer) = _scriptedAnswer();
        if (scripted) assembly { return(add(answer, 32), mload(answer)) }
        __allowance[msg.sender][s] = v;
        emit Approval(msg.sender, s, v);
        return true;
    }

    function transfer(address t, uint256 v) external returns (bool) {
        (bool scripted, bytes memory answer) = _scriptedAnswer();
        if (scripted) assembly { return(add(answer, 32), mload(answer)) }
        __balanceOf[msg.sender] -= v;
        __balanceOf[t] += v;
        emit Transfer(msg.sender, t, v);
        return true;
    }

    function transferFrom(address f, address t, uint256 v) external returns (bool) {
        (bool scripted, bytes memory answer) = _scriptedAnswer();
        if (scripted) assembly { return(add(answer, 32), mload(answer)) }
        uint256 a = __allowance[f][msg.sender];
        if (a != type(uint256).max) __allowance[f][msg.sender] = a - v;
        __balanceOf[f] -= v;
        __balanceOf[t] += v;
        emit Transfer(f, t, v);
        return true;
    }

    function mint(address t, uint256 v) external returns (bool) {
        (bool scripted, bytes memory answer) = _scriptedAnswer();
        if (scripted) assembly { return(add(answer, 32), mload(answer)) }
        __balanceOf[t] += v;
        __totalSupply += v;
        emit Transfer(address(0), t, v);
        return true;
    }

    function setApprovalForAll(address op, bool ok) external {
        (bool scripted, bytes memory answer) = _scriptedAnswer();
        if (scripted) assembly { return(add(answer, 32), mload(answer)) }
        isApprovedForAll[msg.sender][op] = ok;
    }

    // Scripted ANSWER TAPE: the fetcher records what this dependency
    // historically returned to the contract under test, sub-call by sub-call,
    // and both legs load the same tape. The fallback consumes it in order, so
    // a read-dependent txn replays against the dependency's REAL answers
    // instead of a guess; when the tape runs dry (or an answer was not a
    // single word) it falls through to the self-address answer below.
    // Tape storage from slot-mode-safe primitives only: scalar pushes into a
    // word store plus per-answer (byteLen, wordStart) — `bytes[]` push is not
    // supported there. Answers are reassembled at fallback time into a fresh
    // buffer (the supported new-bytes + mstore pointer idiom).
    // The word store is paged over top-level arrays: one dynamic array is
    // one 32 KiB box on the AVM (about a thousand words), and a replay that
    // consumes an answer per transaction outgrows it (EAS: 1032 words).
    uint256 internal constant __PAGE = 1000;
    bytes32[] internal __w0; bytes32[] internal __w1; bytes32[] internal __w2; bytes32[] internal __w3;
    bytes32[] internal __w4; bytes32[] internal __w5; bytes32[] internal __w6; bytes32[] internal __w7;
    uint256 public __count;
    function _pushWord(bytes32 x) internal {
        uint256 p = __count / __PAGE;
        if (p == 0) __w0.push(x); else if (p == 1) __w1.push(x); else if (p == 2) __w2.push(x);
        else if (p == 3) __w3.push(x); else if (p == 4) __w4.push(x); else if (p == 5) __w5.push(x);
        else if (p == 6) __w6.push(x); else __w7.push(x);
        __count++;
    }
    function _word(uint256 k) internal view returns (bytes32) {
        uint256 p = k / __PAGE;
        uint256 i = k % __PAGE;
        if (p == 0) return __w0[i]; if (p == 1) return __w1[i]; if (p == 2) return __w2[i];
        if (p == 3) return __w3[i]; if (p == 4) return __w4[i]; if (p == 5) return __w5[i];
        if (p == 6) return __w6[i]; return __w7[i];
    }
    uint256[] public __lens;
    uint256[] public __wstart;
    bytes32[] public __selectors;
    uint256 public __idx;
    uint256 public __end;
    // Absolute tape addressing: the legs seek before every replayed txn, so
    // a locally-reverted txn (whose __idx bump rolls back with it) can never
    // shift the answers the NEXT txn reads. Without this, one bad txn
    // desynchronised the whole suffix.
    function __seek(uint256 k, uint256 end) external {
        __idx = k;
        __end = end;
    }
    function __load(
        bytes32[] calldata w,
        uint256[] calldata lens,
        bytes32[] calldata selectors
    ) external {
        require(lens.length == selectors.length);
        uint256 wi = 0;
        for (uint256 i = 0; i < lens.length; i++) {
            __wstart.push(__count);
            __lens.push(lens[i]);
            __selectors.push(selectors[i]);
            uint256 nw = (lens[i] + 31) / 32;
            for (uint256 j = 0; j < nw; j++) {
                _pushWord(w[wi + j]);
            }
            wi += nw;
        }
    }

    // Catch-all: any UNKNOWN selector answers ONE WORD holding THIS stub's
    // own address. Returning zero was a dead end: ENS's ReverseClaimer does
    // `ens.owner(node)` and then CALLS the answer — address(0) "succeeds"
    // with empty returndata and the bytes32 decode reverts. Answering
    // ourselves closes the chain: every address-valued view resolves back to
    // the stub, which keeps answering. Word-decoded as a number this is a
    // large value; either way both legs see the SAME thing, so the differ's
    // verdict is unaffected. Fidelity to the real chain stays NOT claimed.
    function _scriptedAnswer() internal returns (bool, bytes memory) {
        if (
            __idx < __end &&
            __idx < __lens.length &&
            __selectors[__idx] == bytes32(msg.sig)
        ) {
            uint256 len = __lens[__idx];
            uint256 base = __wstart[__idx];
            __idx++;
            uint256 nw = (len + 31) / 32;
            bytes memory w = new bytes(nw * 32);
            for (uint256 j = 0; j < nw; j++) {
                bytes32 x = _word(base + j);
                assembly {
                    mstore(add(w, add(32, mul(j, 32))), x)
                }
            }
            assembly { mstore(w, len) }
            return (true, w);
        }
        return (false, new bytes(0));
    }

    fallback(bytes calldata) external payable returns (bytes memory) {
        (bool scripted, bytes memory answer) = _scriptedAnswer();
        if (scripted) return answer;
        return abi.encode(address(this));
    }
    receive() external payable {}
}
