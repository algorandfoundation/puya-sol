"""StorageWordCache: within a statement list, a page word read again with no
write, call or box operation in between reads the earlier value, and a word
written twice with nothing reading the box in between keeps only the later
write. No stored value changes, so pin the helper-call counts in the AWST. The
removed write does show in the box's length: the box ends as the later write
alone leaves it (storage-format.md, "A word written twice").
"""
import base64
import collections

import pytest
from Crypto.Hash import keccak

from framework import as_int
from framework.compile import awst_roots, compile_sol
from framework.dual import awst_nodes, body_method


def _page_calls(roots, routine):
    """(reads, writes) of the page helpers (`__page_*` for declared words, `__far_*`
    for hashed ones) inside the body of one function of the emitted contract."""
    (contract,) = [root for root in roots if root.get("_type") == "Contract"]
    counts = collections.Counter()
    for node in awst_nodes(body_method(contract["methods"], routine)):
        target = node.get("target")
        if node.get("_type") == "SubroutineCallExpression" and isinstance(target, dict):
            helper = target.get("target", "").rsplit("__", 1)[-1]
            if helper.startswith(("page_", "far_")):
                counts["read" if "_read" in helper else "write"] += 1
    return counts["read"], counts["write"]


SOURCE = """
pragma solidity ^0.8.20;
contract Words {
    uint64 a; uint64 b; uint64 c; uint64 d;                 // one packed word
    struct S { uint32 size; uint64 ts; bool open; }
    mapping(address => S) pos;
    uint256 n;
    function bump() external { a += 1; b += 2; c += 3; }
    function init(address w) external { S storage p = pos[w]; p.size = 7; p.ts = uint64(block.timestamp); p.open = true; }
    function other() internal view returns (uint256) { return address(this).balance; }
    function split(uint256 v) external { n = v; uint256 k = other(); n = n + k; }
    function guarded(uint256 v) external { n = v; if (v > 5) { n = 0; } require(n < 3); }
    function values() external view returns (uint64, uint64, uint64, uint64) { return (a, b, c, d); }
    function keep(address w) external returns (uint256) { n = 1; uint256 s = pos[w].size; n = 2; return s; }
    function seven() external returns (uint256) { n = 7; return n; }
    function twice() external { n = 1; n = 2; }
    mapping(uint256 => uint256) m;
    function swap(uint256 x, uint256 y) external returns (uint256, uint256) {
        m[0] = x; m[1] = y; (m[0], m[1]) = (m[1], m[0]); return (m[0], m[1]);
    }
}
"""


def test_word_reads_and_writes_are_merged(tmp_path):
    source = tmp_path / "words.sol"
    source.write_text(SOURCE)
    out = awst_roots(compile_sol(source, tmp_path / "words"))
    assert _page_calls(out, "bump") == (1, 1)      # three lane read-modify-writes of one word
    assert _page_calls(out, "init") == (1, 1)      # three member writes at a mapping entry
    assert _page_calls(out, "values") == (1, 0)    # one word, four lanes
    # a call may touch the box: the write before it stays and the read after it hits the box
    assert _page_calls(out, "split") == (1, 2)
    # a branch ends the block: the write before it stays, the read after it hits the box
    assert _page_calls(out, "guarded") == (1, 2)
    # a read through a hashed key is another page box: the write before it is dead too
    assert _page_calls(out, "keep") == (1, 1)
    # a constant is read back, not forwarded (Puya would fold its padded word into a pool constant)
    assert _page_calls(out, "seven") == (1, 1)
    # a word overwritten before any read of its box: only the later write stays
    assert _page_calls(out, "twice") == (0, 1)
    # the writes key the word through a handle temp, the reads spell it out: both
    # render as the key, so the swap's reads take the pending values and the
    # first writes are dead
    assert _page_calls(out, "swap") == (0, 2)


OBSERVER = """
pragma solidity >=0.8.0;
import {Global, Account} from "libs/AVM.sol";
contract StorageObserver {
    uint256 x;
    function observe() external returns (uint64 m) {
        x = 1;
        m = Account.minBalance(Global.currentApplicationAddress());
        x = 0;
    }
    function observeBetweenCall() external returns (uint64 m) {
        x = 1;
        m = middle();
        x = 0;
    }
    function middle() internal view returns (uint64) {
        return Account.minBalance(Global.currentApplicationAddress());
    }
    function arithmetic(uint256 v) external { x = v; uint256 w = v * 3 + 1; x = w; }
}
"""


def test_min_balance_keeps_the_write_before_it(tmp_path):
    """min_balance observes the page box a write may create: the write stays.
    Pure intrinsics in between still let the overwritten write go."""
    source = tmp_path / "observer.sol"
    source.write_text(OBSERVER)
    out = awst_roots(compile_sol(source, tmp_path / "observer"))
    assert _page_calls(out, "observe") == (0, 2)
    assert _page_calls(out, "arithmetic") == (0, 1)


def test_min_balance_sees_the_page_allocation(harness):
    """Each call on a fresh app (no page box yet): both shapes observe the box."""
    observed = []
    for method in ("observe()", "observeBetweenCall()"):
        app = harness.compile_and_deploy("puyasolRegression/contracts/storage_minBalanceObserver.sol")
        observed.append(harness.call(app, method, extra_fee=20_000).abi_return)
    assert observed[0] == observed[1] > 100_000, observed


TWICE = """
pragma solidity ^0.8.20;
contract WrittenTwice {
    struct S { uint256 a; uint256 b; uint256 c; uint256 d; }
    uint256 count;
    uint256[9] pad;
    uint256 tail;                       // slot 10
    mapping(uint256 => S) m;            // slot 11
    function poke() external { count += 1; }
    function setA(uint256 k, uint256 v) external { m[k].a = v; }
    function setD(uint256 k, uint256 v) external { m[k].d = v; }
    function twiceA(uint256 k, uint256 v, uint256 w) external { S storage s = m[k]; s.a = v; s.a = w; }
    function twiceD(uint256 k, uint256 v, uint256 w) external { S storage s = m[k]; s.d = v; s.d = w; }
    function sum(uint256 k) external view returns (uint256) { S storage s = m[k]; return s.a + s.b + s.c + s.d; }
    function setTail(uint256 v) external { tail = v; }
    function twiceTail(uint256 v, uint256 w) external { tail = v; tail = w; }
    function getTail() external view returns (uint256) { return tail; }
}
"""


def _entry_slot(key):
    """The first slot of entry `key` of WrittenTwice's mapping (slot 11)."""
    data = key.to_bytes(32, "big") + (11).to_bytes(32, "big")
    return int.from_bytes(keccak.new(digest_bits=256, data=data).digest(), "big")


@pytest.mark.parametrize("via_yul_behavior", [False, True], ids=["legacy", "via-ir"])
def test_a_word_written_twice_leaves_the_box_of_the_later_write(harness, tmp_path, via_yul_behavior):
    """Stored values are solc's (0.8.39 on py-evm: sum 5, 5, 5, 9, 9 and tail 0). The box of the block that writes
    twice is the one its later write alone leaves; the same two writes in two transactions leave another."""
    source = tmp_path / "WrittenTwice.sol"
    source.write_text(TWICE)
    artifacts = harness.compile(source, via_yul_behavior=via_yul_behavior)
    app = harness.deploy(artifacts, "WrittenTwice", fund_wei=20_000_000)

    def call(sig, *args):
        return harness.call(app, sig, *args, extra_fee=30_000, budget_pool=8)

    def boxes():
        algod = harness.localnet.algod
        names = [base64.b64decode(b["name"]) for b in algod.application_boxes(app.app_id).get("boxes", [])]
        return {n: len(base64.b64decode(algod.application_box_by_name(app.app_id, n)["value"])) for n in names}

    # Entries whose four words lie on one page and start past its word 0: the box has a start byte.
    keys = (k for k in range(1, 1000) if 1 <= _entry_slot(k) % 64 <= 60)

    def entry(steps, total):
        """A fresh entry after `steps`: its stored sum is `total`; the length of its page box."""
        key = next(keys)
        for sig, *values in steps:
            call(sig, key, *values)
        assert as_int(call("sum(uint256)", key).abi_return) == total
        slot = _entry_slot(key)
        return boxes()[(slot - slot % 64).to_bytes(32, "big")]

    set_a, set_d = "setA(uint256,uint256)", "setD(uint256,uint256)"
    twice_a, twice_d = "twiceA(uint256,uint256,uint256)", "twiceD(uint256,uint256,uint256)"
    # Word d, three past the one stored word, written 7 and then 0.
    assert entry([(set_a, 5), (twice_d, 7, 0)], 5) == 1 + 32           # one block: nothing grew
    assert entry([(set_a, 5), (set_d, 0)], 5) == 1 + 32                # as the later write alone
    assert entry([(set_a, 5), (set_d, 7), (set_d, 0)], 5) == 1 + 3 * 32  # two transactions: grown, cut at d
    # A range of a and two zero words; a written 0 and then 9.
    range_of_three = [(set_a, 5), (set_d, 7), (set_d, 0)]
    assert entry([*range_of_three, (twice_a, 0, 9)], 9) == 1 + 3 * 32  # one block: in place
    assert entry([*range_of_three, (set_a, 0), (set_a, 9)], 9) == 1 + 32  # two transactions: deleted, made anew

    # The declared page holds word 0; `tail` is word 10.
    def declared():
        (length,) = [size for name, size in boxes().items() if name[:30] == bytes(30)]
        return length

    call("poke()")
    assert declared() == 32
    call("twiceTail(uint256,uint256)", 7, 0)
    assert declared() == 32 and as_int(call("getTail()").abi_return) == 0    # one block: the page did not grow
    call("setTail(uint256)", 7)
    call("setTail(uint256)", 0)
    assert declared() == 11 * 32 and as_int(call("getTail()").abi_return) == 0  # two transactions: grown and kept
