"""User declarations named like generated code.

A user member reusing a synthesized helper's name was adopted as that helper
(a user `__evm_npy` became every route's non-payable guard) or silently lost
one of the two bodies: such members are rejected. A helper the contract does
not call is not generated, and its name is the user's. Generated LOCALS carry `~`
(awst::kGeneratedMark), which no Solidity or Yul identifier contains, so a
parameter, local or Yul variable of any name compiles and keeps its own value
next to the frame's temps; no local name is reserved. An ARC4 method's
arguments carry its parameters' names in ARC-56. Names that merely start with
`__` stay valid.
"""
import json

import pytest
from Crypto.Hash import keccak
from eth_abi import encode

from framework import as_int
from framework.compile import CompileError
from framework.dual import compile_source
from framework.evm import evm_call
from framework.revert import Panic

PROFILES = [[], ["--contract-abi", "evm"]]
FIXTURE = "puyasolRegression/contracts/generated_name_collisions.sol"


def _compile(harness, tmp_path, body, extra=()):
    source = tmp_path / "collision.sol"
    source.write_text("// SPDX-License-Identifier: MIT\npragma solidity ^0.8.20;\n" + body)
    return harness.compile(source, extra_args=list(extra))


@pytest.mark.parametrize("profile", PROFILES, ids=["arc4", "evm"])
def test_user_member_named_like_the_payable_guard(harness, tmp_path, profile):
    with pytest.raises(CompileError, match="member '__evm_npy' is defined twice"):
        _compile(harness, tmp_path, """
            contract C {
                uint256 public hits;
                function __evm_npy() public { hits += 1; }
                function ping() external { hits += 10; }
            }""", profile)


def test_user_member_named_like_the_fallback_entry(harness, tmp_path):
    with pytest.raises(CompileError, match="member '__fallback' is defined twice"):
        _compile(harness, tmp_path, """
            contract C {
                uint256 public hits;
                function __fallback() public { hits += 1; }
                fallback() external { hits += 10; }
            }""")


def test_user_state_named_like_the_pending_constructor_flag(harness, tmp_path):
    # State lives in slots, so a user `__ctor_pending` no longer shares the flag's global.
    artifacts = _compile(harness, tmp_path, """
        contract C {
            uint64 __ctor_pending;
            uint256 public total;
            constructor() { total = 7; }
            function bump(uint64 v) external returns (uint64, uint256) {
                __ctor_pending += v; total += 1; return (__ctor_pending, total);
            }
        }""")
    app = harness.deploy(artifacts, "C")
    assert as_int(harness.call(app, "total()").abi_return) == 7
    for expected in ((5, 8), (10, 9)):
        assert tuple(map(as_int, harness.call(app, "bump(uint64)", 5).abi_return)) == expected


def test_arc4_argument_names_are_the_parameters(harness, tmp_path):
    """ARC-56 names an ARC4 method's arguments after its parameters (the wire arguments, decoded into `<p>~`); a
    parameter may be called `__arc4_x` beside `x`, and `_amount` beside `amount`; an unnamed one is `~param<i>`."""
    artifacts = _compile(harness, tmp_path, """
        contract C {
            uint256 public total;
            function f(uint256 x, uint256 __arc4_x, uint8 amount, uint8 _amount, uint16) external returns (uint256) {
                total = x + __arc4_x * 10 + uint256(amount) * 100 + uint256(_amount) * 1000;
                return total;
            }
            function g(string memory label, uint256[] memory xs, bool flag) external pure returns (uint256) {
                return bytes(label).length + xs.length * 10 + (flag ? 100 : 0);
            }
        }""")
    spec = json.loads(artifacts.by_contract["C"]["arc56"].read_text())
    args = {m["name"]: [a.get("name") for a in m["args"]] for m in spec["methods"]}
    assert args["f"] == ["x", "__arc4_x", "amount", "_amount", "~param4"]
    assert args["g"] == ["label", "xs", "flag"]
    app = harness.deploy(artifacts, "C")
    assert as_int(harness.call(app, "f(uint256,uint256,uint8,uint8,uint16)", 1, 2, 3, 4, 5).abi_return) == 4321
    assert as_int(harness.call(app, "g(string,uint256[],bool)", "abc", [7, 8], True).abi_return) == 123


def _call(harness, app, profile, signature, args, returns):
    if profile == "arc4":
        value = harness.call(app, signature, *args).abi_return
        return tuple(as_int(v) for v in value) if len(returns) > 1 else as_int(value)
    out = evm_call(harness, app, signature, args, returns=returns)
    return tuple(as_int(v) for v in out) if len(returns) > 1 else as_int(out[0])


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_locals_named_like_generated_locals(harness, profile):
    """`_param1` beside an unnamed parameter (GenerateLendingPools), `__checked_0`, `__tuple_destination`, `__cd_blob`,
    `__seq_0`, `__word_0` and Yul `__checked_0` / `_param1` / `__memrange_0`, each in a frame with those temps."""
    app = harness.compile_and_deploy(FIXTURE, contract_name="GeneratedNameCollisions", extra_args=["--contract-abi", profile])
    assert _call(harness, app, profile, "lend(uint256,uint256,uint256)", (7, 3, 4), ("uint256",)) == 34
    assert _call(harness, app, profile, "checkedTemps(uint256,uint256)", (5, 6), ("uint256",)) == 17
    assert _call(harness, app, profile, "tuples(uint256,uint256)", (10, 20), ("uint256", "uint256")) == (11, 22)
    assert _call(harness, app, profile, "calldataNames(bytes,uint256)", (b"\x09\x02\x03", 4), ("uint256",)) == 16
    assert _call(harness, app, profile, "yulNames(uint256)", (5,), ("uint256",)) == 18
    assert _call(harness, app, profile, "locals(uint256)", (1,), ("uint256",)) == 7
    if profile == "evm":  # checked arithmetic beside a parameter named like its temp still reverts
        evm_call(harness, app, "checkedTemps(uint256,uint256)", ((1 << 256) - 1, 1), returns=("uint256",), reverts=Panic(0x11))


def test_double_underscore_names_stay_valid_arc4(harness, tmp_path):
    artifacts = _compile(harness, tmp_path, """
        contract Token {
            string public name;
            uint256 public total;
            constructor(string memory __name, uint256 __supply) { name = __name; total = __supply; }
            function bump(uint256 __amount) external returns (uint256 __r) { total += __amount; __r = total; }
        }""")
    app = harness.deploy(artifacts, "Token", ctor_args=["Frax", 7])
    assert as_int(harness.call(app, "bump(uint256)", 5).abi_return) == 12
    assert harness.call(app, "name()").abi_return == "Frax"


def test_double_underscore_names_stay_valid_evm(harness, tmp_path):
    artifacts = _compile(harness, tmp_path, """
        contract Token {
            uint256 public total;
            constructor(uint256 __supply) { total = __supply; }
            function bump(uint256 __amount) external returns (uint256 __r) { total += __amount; __r = total; }
        }""", ["--contract-abi", "evm"])
    app = harness.deploy(artifacts, "Token", ctor_args=[7])
    selector = keccak.new(digest_bits=256, data=b"bump(uint256)").digest()[:4]
    result = harness.call_raw(app, selector, extra_args=(encode(["uint256"], [5]),))
    payload = next(log[4:] for log in reversed(result.logs) if log.startswith(bytes.fromhex("151f7c75")))
    assert int.from_bytes(payload, "big") == 12


def test_parameters_named_like_the_inline_array_copy_locals(harness, tmp_path):
    """A fixed storage array too large for one value is copied by statements in the user's function: their locals
    took the names `cpcount`, `cpwords` and `cpto_slot` (solc returns the arguments, 7 and 9)."""
    artifacts = _compile(harness, tmp_path, """
        contract C {
            uint256[200] a;
            uint256[200] b;
            function setB(uint256 i, uint256 v) external { b[i] = v; }
            function getA(uint256 i) external view returns (uint256) { return a[i]; }
            function copy(uint64 cpcount, uint64 cpwords, uint256 cpto_slot) external returns (uint64, uint64, uint256) {
                a = b;
                return (cpcount, cpwords, cpto_slot);
            }
        }""")
    app = harness.deploy(artifacts, "C")
    harness.call(app, "setB(uint256,uint256)", 199, 41)
    result = harness.call(app, "copy(uint64,uint64,uint256)", 7, 9, 11, extra_fee=40_000, budget_pool=8).abi_return
    assert tuple(map(as_int, result)) == (7, 9, 11)
    assert as_int(harness.call(app, "getA(uint256)", 199).abi_return) == 41


LEAVES = ("__evm_npy", "__evm_decw", "__evm_deco", "__evm_arga")


@pytest.mark.parametrize("extra, expected", [
    ((), ["__evm_npy"]),
    (("--evm-calldata-routes",), ["__evm_deco", "__evm_decw", "__evm_npy"]),
    (("--contract-abi", "evm"), ["__evm_arga", "__evm_deco", "__evm_decw", "__evm_npy"]),
], ids=["arc4", "arc4-calldata-routes", "evm"])
def test_a_contract_has_the_entry_leaves_it_calls(tmp_path, extra, expected):
    """The non-payable guard and the calldata leaves are created by their first call: a contract that decodes no
    EVM calldata has the guard alone, and one whose routes all take value has no leaf."""
    result, roots, _ = compile_source(tmp_path, """contract C {
        mapping(address => uint256) public balance;
        function credit(address to, bytes calldata note) external { balance[to] += note.length; }
    }
    contract Mixed {
        uint256 public total;
        function pay() external payable { total += msg.value; }
    }
    contract Payable {
        function pay() external payable {}
    }""", extra=extra)
    assert result.returncode == 0, result.stderr[-2000:]
    leaves = {root["name"]: sorted(method["member_name"] for method in root["methods"] if method["member_name"] in LEAVES)
              for root in roots if root.get("_type") == "Contract"}
    assert leaves["C"] == expected
    # `total()` is the one guarded route; `pay()` takes value and no argument.
    assert leaves["Mixed"] == ["__evm_npy"]
    assert leaves["Payable"] == []


def test_user_member_named_like_a_leaf_the_contract_does_not_call(tmp_path):
    """Without a route that decodes EVM calldata the word leaf does not exist, and a member called `__evm_decw`
    is the user's. Under the EVM ABI the member's own route decodes a word: the name is taken."""
    source = """contract C {
        uint256 public hits;
        function __evm_decw(uint64 step) public returns (uint256) { hits += step; return hits; }
    }"""
    result, _, _ = compile_source(tmp_path, source, backend=True)
    assert result.returncode == 0, result.stderr[-2000:]
    result, _, _ = compile_source(tmp_path, source, extra=("--contract-abi", "evm"))
    assert result.returncode != 0
    assert "member '__evm_decw' is defined twice" in result.stderr + result.stdout
