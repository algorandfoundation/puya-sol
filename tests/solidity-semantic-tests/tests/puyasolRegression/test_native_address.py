"""One address width per program, set by the profile: 160 bits under the EVM ABI, the 32-byte account under ARC4."""
import subprocess
from pathlib import Path

import pytest

from framework.paths import COMPILER

SOURCE = Path(__file__).parent / "contracts" / "native_address.sol"


def _compile(tmp_path, *args):
    return subprocess.run([str(COMPILER), "--source", str(SOURCE), "--no-puya", "--output-dir", str(tmp_path), *args],
                          capture_output=True, text=True)


@pytest.mark.parametrize("abi", ["evm", "arc4"])
def test_the_fixture_compiles_under_both_profiles(tmp_path, abi):
    run = _compile(tmp_path, "--contract-abi", abi)
    assert run.returncode == 0, run.stdout + run.stderr


def test_evm_constructor_addresses_nested_in_arrays_and_structs(harness):
    """Under evm addresses a constructor's address arguments enter the 160-bit namespace at any depth (the EVM
    lifecycle route decodes them with the padding-checked address decoder): the three credits land on one key,
    1 + 2 + 4 = 7, read back with the 20-byte address."""
    from eth_abi import encode
    from algosdk.encoding import decode_address
    from framework.values import evm_selector

    me = "0x" + decode_address(harness.localnet.account.address)[-20:].hex()
    compiled = harness.compile("puyasolRegression/contracts/native_address_ctor.sol",
                               extra_args=["--contract-abi", "evm"])
    app = harness.deploy(compiled, ctor_args=[me, [me], (me, 4)])
    r = harness.call_raw(app, evm_selector("credit(address)"), extra_args=(encode(["address"], [me]),))
    assert int.from_bytes(r.logs[-1][4:], "big") == 7


ALGORAND_ERRORS = {
    "uint160": ("function f(address a) external pure returns (uint160) { return uint160(a); }",
                "`uint160(address)`"),
    "bytes20": ("function f(address a) external pure returns (bytes20) { return bytes20(a); }",
                "`bytes20(address)`"),
    "packed": ("function f(address a) external pure returns (bytes memory) { return abi.encodePacked(a); }",
               "abi.encodePacked(address)"),
    "slot": ("address owner; bool paused; function f() external view returns (bool) { return paused; }",
             "`owner`: an address packed beside other fields"),
}


@pytest.mark.parametrize("case", sorted(ALGORAND_ERRORS))
def test_algorand_addresses_have_no_20_byte_form(tmp_path, case):
    """Q5: under algorand addresses (ARC4) these forms are compile errors; the EVM profile accepts them."""
    body, message = ALGORAND_ERRORS[case]
    source = tmp_path / "c.sol"
    source.write_text("// SPDX-License-Identifier: MIT\npragma solidity ^0.8.0;\ncontract C { " + body + " }\n")
    run = lambda *args: subprocess.run([str(COMPILER), "--source", str(source), "--no-puya",
                                        "--output-dir", str(tmp_path / "out"), *args], capture_output=True, text=True)
    arc4 = run()
    assert arc4.returncode != 0 and message in arc4.stdout + arc4.stderr
    evm = run("--contract-abi", "evm")
    assert evm.returncode == 0, evm.stdout + evm.stderr


def test_address_literal_warns_under_algorand_addresses(tmp_path):
    """Q4: a 20-byte address literal names a keyless account: a warning, not an error."""
    source = tmp_path / "c.sol"
    source.write_text("// SPDX-License-Identifier: MIT\npragma solidity ^0.8.0;\n"
                      "contract C { address constant A = 0x1111111111111111111111111111111111111111;\n"
                      "  function f() external pure returns (address) { return A; } }\n")
    run = subprocess.run([str(COMPILER), "--source", str(source), "--no-puya", "--output-dir", str(tmp_path / "o")],
                         capture_output=True, text=True)
    assert run.returncode == 0, run.stdout + run.stderr
    assert "a 20-byte address literal names a keyless account" in run.stdout + run.stderr


def _compile_arc4_body(tmp_path, body, *args):
    source = tmp_path / "c.sol"
    source.write_text("// SPDX-License-Identifier: MIT\npragma solidity ^0.8.0;\ncontract C { " + body + " }\n")
    return subprocess.run([str(COMPILER), "--source", str(source), "--no-puya", "--output-dir", str(tmp_path / "o"),
                           *args], capture_output=True, text=True)


FROM_160_BITS = {
    "uint160": ("function f(uint160 x) external pure returns (address) { return address(x); }",
                "`address(uint160)` names a keyless account", ()),
    "bytes20": ("function f(bytes20 x) external pure returns (address) { return address(x); }",
                "`address(bytes20)` names a keyless account", ()),
    "number": ("function f() external pure returns (address) { return address(0x10000000000000000); }",
               "an `address` of a number names a keyless account", ()),
    "uint160 max": ("function f() external pure returns (address) { return address(type(uint160).max); }",
                    "`address(uint160)` names a keyless account", ()),
    "ecrecover": ("function f(bytes32 h, uint8 v, bytes32 r, bytes32 s) external pure returns (address) {"
                  " return ecrecover(h, v, r, s); }", "ecrecover's result names a keyless account", ()),
    "coinbase": ("function f() external view returns (address) { return block.coinbase; }",
                 "block.coinbase (--evm-coinbase) names a keyless account",
                 ("--evm-coinbase", "0x2222222222222222222222222222222222222222")),
    "coinbase in assembly": ("function f() external view returns (uint256 w) { assembly { w := coinbase() } }",
                             "block.coinbase (--evm-coinbase) names a keyless account",
                             ("--evm-coinbase", "0x2222222222222222222222222222222222222222")),
}


@pytest.mark.parametrize("case", sorted(FROM_160_BITS))
def test_a_160_bit_value_becoming_an_address_warns_under_algorand_addresses(tmp_path, case):
    """Under algorand addresses every value that becomes an address from 160 bits is 12 zero bytes ++ its 20 bytes,
    an account no one holds a key for: the same warning as a 20-byte literal. The EVM profile keeps 160-bit
    addresses and says nothing."""
    body, message, args = FROM_160_BITS[case]
    arc4 = _compile_arc4_body(tmp_path, body, *args)
    assert arc4.returncode == 0, arc4.stdout + arc4.stderr
    assert message in arc4.stdout + arc4.stderr
    evm = _compile_arc4_body(tmp_path, body, "--contract-abi", "evm", *args)
    assert evm.returncode == 0, evm.stdout + evm.stderr
    assert "names a keyless account" not in evm.stdout + evm.stderr


EXACT_ADDRESSES = {
    "zero": "function f() external pure returns (address) { return address(0); }",
    "uint160 zero": "function f() external pure returns (address) { return address(uint160(0)); }",
    "application id": "function f() external pure returns (address) { return address(0x1234); }",
    "small literal": "function f() external pure returns (address) {"
                     " return 0x0000000000000000000000000000000000001234; }",
    "this": "function f() external view returns (address) { return address(this); }",
    "sender": "function f() external view returns (address) { return msg.sender; }",
}


@pytest.mark.parametrize("case", sorted(EXACT_ADDRESSES))
def test_an_address_that_names_its_account_does_not_warn(tmp_path, case):
    """The zero address, an application's address (24 zero bytes ++ its id) and the 32-byte accounts the program
    reads name what they say: no warning."""
    run = _compile_arc4_body(tmp_path, EXACT_ADDRESSES[case])
    assert run.returncode == 0, run.stdout + run.stderr
    assert "names a keyless account" not in run.stdout + run.stderr
