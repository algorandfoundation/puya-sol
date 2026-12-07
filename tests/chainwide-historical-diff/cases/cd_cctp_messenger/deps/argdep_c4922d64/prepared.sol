// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract StubERC20 {
    // name/symbol as PURE functions, not initialised state: an aggregate state
    // initializer is not supported under --evm-storage-layout, and the dep is
    // compiled with whatever mode the case runs in.
    function name() external pure returns (string memory) { return "USDC"; }
    function symbol() external pure returns (string memory) { return "USDC"; }
    uint8 public constant decimals = 6;
    uint256 public totalSupply;
    mapping(address => uint256) public balanceOf;
    mapping(address => mapping(address => uint256)) public allowance;
    mapping(address => mapping(address => bool)) public isApprovedForAll;

    event Transfer(address indexed from, address indexed to, uint256 value);
    event Approval(address indexed owner, address indexed spender, uint256 value);

    function approve(address s, uint256 v) external returns (bool) {
        allowance[msg.sender][s] = v;
        emit Approval(msg.sender, s, v);
        return true;
    }

    function transfer(address t, uint256 v) external returns (bool) {
        // FAUCET DEBIT — see transferFrom.
        if (balanceOf[msg.sender] < v) {
            totalSupply += v - balanceOf[msg.sender];
            balanceOf[msg.sender] = v;
        }
        balanceOf[msg.sender] -= v;
        balanceOf[t] += v;
        emit Transfer(msg.sender, t, v);
        return true;
    }

    function transferFrom(address f, address t, uint256 v) external returns (bool) {
        // FAUCET DEBIT: a replay opens with an empty ledger, so a real
        // balance check would revert every historical transfer and the
        // closed-world filter would skip the contract's whole hot path.
        // Top up instead — identical on both legs.
        if (balanceOf[f] < v) {
            totalSupply += v - balanceOf[f];
            balanceOf[f] = v;
        }
        uint256 a = allowance[f][msg.sender];
        if (a != type(uint256).max) {
            if (a < v) {
                a = v;
            }
            allowance[f][msg.sender] = a - v;
        }
        balanceOf[f] -= v;
        balanceOf[t] += v;
        emit Transfer(f, t, v);
        return true;
    }

    function mint(address t, uint256 v) external returns (bool) {
        balanceOf[t] += v;
        totalSupply += v;
        emit Transfer(address(0), t, v);
        return true;
    }

    function setApprovalForAll(address op, bool ok) external {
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
    bytes32[] public __words;
    uint256[] public __lens;
    uint256[] public __wstart;
    uint256 public __idx;
    // Absolute tape addressing: the legs seek before every replayed txn, so
    // a locally-reverted txn (whose __idx bump rolls back with it) can never
    // shift the answers the NEXT txn reads. Without this, one bad txn
    // desynchronised the whole suffix.
    function __seek(uint256 k) external {
        __idx = k;
    }
    function __load(bytes32[] calldata w, uint256[] calldata lens) external {
        uint256 wi = 0;
        for (uint256 i = 0; i < lens.length; i++) {
            __wstart.push(__words.length);
            __lens.push(lens[i]);
            uint256 nw = (lens[i] + 31) / 32;
            for (uint256 j = 0; j < nw; j++) {
                __words.push(w[wi + j]);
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
    fallback() external payable {
        if (__idx < __lens.length) {
            uint256 len = __lens[__idx];
            uint256 base = __wstart[__idx];
            __idx++;
            uint256 nw = (len + 31) / 32;
            bytes memory w = new bytes(nw * 32);
            for (uint256 j = 0; j < nw; j++) {
                bytes32 x = __words[base + j];
                assembly {
                    mstore(add(w, add(32, mul(j, 32))), x)
                }
            }
            assembly {
                return(add(w, 32), len)
            }
        }
        assembly {
            mstore(0x00, address())
            return(0x00, 0x20)
        }
    }
    receive() external payable {}
}
