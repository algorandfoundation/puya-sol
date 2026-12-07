"""Root inventory, actual LogicSig marker identity, and imported source spans."""


import pytest
from framework.dual import compile_source


def test_logicsig_name_is_not_identity(tmp_path):
    result, roots, _ = compile_source(tmp_path, """
        contract LogicSig { modifier logicsig() { _; }
            function approve() public pure logicsig returns(bool) { return true; }
        }
    """, backend=True)
    assert result.returncode == 0, result.stderr
    assert any(root["_type"] == "Contract" and root["name"] == "LogicSig" for root in roots)
    assert not any(root["_type"] == "LogicSignature" for root in roots)


def test_a_modifier_named_logicsig_does_not_root_a_function(tmp_path):
    """Only the resolved LogicSig marker (libs/AVM.sol) keeps an unused function; a
    user modifier spelled `logicsig` prunes like any other."""
    result, roots, _ = compile_source(tmp_path, """
        contract C { modifier logicsig() { _; }
            function used() external pure returns (uint256) { return 1; }
            function unusedMarked() internal pure logicsig returns (bool) { return true; }
            function unusedPlain() internal pure returns (bool) { return false; }
        }
    """)
    assert result.returncode == 0, result.stderr
    contract = next(root for root in roots if root["_type"] == "Contract" and root["name"] == "C")
    assert not [m["member_name"] for m in contract["methods"] if m["member_name"].startswith("__solfn_")]


@pytest.mark.parametrize("body", [
    "function a() public pure logicsig returns(bool) { return true; } "
    "function b() public pure logicsig returns(bool) { return false; }",
    "function a() public pure logicsig returns(uint64) { return 1; }",
    "function a() public pure returns(bool) { return true; } "
    "function b() public pure returns(bool) { return false; }",
])
def test_logicsig_rejects_ambiguous_or_invalid_entry(tmp_path, body):
    result, _, _ = compile_source(tmp_path,
        'import {LogicSig} from "libs/AVM.sol"; contract Signature is LogicSig {' + body + '}')
    assert result.returncode != 0
    assert "entry" in result.stderr and "LogicSig" in result.stderr


@pytest.mark.parametrize("inherited", [False, True])
def test_logicsig_helpers_and_resolved_entry(tmp_path, inherited):
    base = "abstract contract Base" if inherited else "contract Signature"
    source = 'import {LogicSig} from "libs/AVM.sol"; ' + base + """ is LogicSig {
        function approve() public pure logicsig returns(bool) { return helper(); }
        function approve(uint64 x) public pure returns(bool) { return x == 7; }
        function helper() internal pure returns(bool) { return true; }
    }""" + ("contract Signature is Base {}" if inherited else "")
    result, roots, _ = compile_source(tmp_path, source, backend=True)
    assert result.returncode == 0, result.stdout + result.stderr
    signatures = [root for root in roots if root["_type"] == "LogicSignature"]
    assert len(signatures) == 1
    assert signatures[0]["program"]["name"] == "approve()"
    assert any(root["_type"] == "Subroutine" for root in roots)


@pytest.mark.parametrize("mixed", [False, True])
@pytest.mark.parametrize("reverse", [False, True])
def test_all_deployable_libraries(tmp_path, mixed, reverse):
    libraries = [f"library {name} {{ function value() external pure returns(uint64) {{ return {n}; }} }}"
                 for n, name in enumerate(("FirstLibrary", "SecondLibrary"), 1)]
    if reverse:
        libraries.reverse()
    source = "\n".join(libraries)
    if mixed:
        source += "contract Ordinary { function value() external pure returns(uint64) { return 3; } }"
    result, roots, output = compile_source(tmp_path, source, backend=True)
    assert result.returncode == 0, result.stdout + result.stderr
    names = {root["name"] for root in roots if root["_type"] == "Contract"}
    assert names == {"FirstLibrary", "SecondLibrary"} | ({"Ordinary"} if mixed else set())
    for name in names:
        assert (output / (name + ".approval.bin")).is_file(), name


def test_imported_source_location(tmp_path):
    library = tmp_path / "Library.sol"
    library.write_text("pragma solidity ^0.8.20;\n\nlibrary Library {\n"
                       "    function add(uint64 n) internal pure returns(uint64) { return n + 1; }\n}\n")
    result, roots, _ = compile_source(tmp_path, """
        import {Library} from "Library.sol";
        contract C { function f(uint64 n) public pure returns(uint64) { return Library.add(n); } }
    """)
    assert result.returncode == 0, result.stderr
    contract = next(root for root in roots if root["_type"] == "Contract" and root["name"] == "C")
    sub = next(method for method in contract["methods"] if method["member_name"].startswith("__hostfn_Library_add_"))
    span = sub["source_location"]
    # The source unit name of the imported file, rooted as the backend requires.
    assert span["file"] == "/Library.sol"
    assert span["line"] == span["end_line"] == 4
    assert span["column"] == 4 and span["end_column"] > 4

    def nodes(value):
        if isinstance(value, dict):
            if "_type" in value:
                yield value
            for child in value.values():
                yield from nodes(child)
        elif isinstance(value, list):
            for child in value:
                yield from nodes(child)

    expressions = [node for node in nodes(sub) if node["_type"] in
                   {"UInt64BinaryOperation", "IntegerConstant", "VarExpression"}]
    assert expressions
    for expression in expressions:
        assert expression["source_location"]["file"] == "/Library.sol", expression
        assert expression["source_location"]["line"] == 4, expression


def test_logicsig_helper_runtime(tmp_path, localnet):
    from algosdk.error import AlgodHTTPError
    from algosdk.transaction import LogicSigAccount, LogicSigTransaction, PaymentTxn, wait_for_confirmation

    result, _, output = compile_source(tmp_path, '''
        import {LogicSig, Txn} from "libs/AVM.sol";
        contract Signature is LogicSig {
            function approve() public view logicsig returns(bool) { return helper(); }
            function helper() internal view returns(bool) { return Txn.fee() == 1000; }
        }
    ''', backend=True)
    assert result.returncode == 0, result.stdout + result.stderr
    program = next(output.glob("Signature*.bin")).read_bytes()
    signature = LogicSigAccount(program)
    signature.sign(localnet.account.private_key)

    def payment(fee):
        params = localnet.algod.suggested_params()
        params.flat_fee, params.fee = True, fee
        return LogicSigTransaction(PaymentTxn(localnet.account.address, params,
            localnet.account.address, 0, note=str(tmp_path).encode()), signature)

    txid = localnet.algod.send_transaction(payment(1000))
    assert wait_for_confirmation(localnet.algod, txid, 4)["confirmed-round"] > 0
    with pytest.raises(AlgodHTTPError, match="rejected by logic"):
        localnet.algod.send_transaction(payment(2000))


def test_logicsig_ignores_preceding_payment(tmp_path, localnet):
    """A LogicSig has no application: an earlier payment in the group is not
    value sent to it, so no non-payable guard may reject the signature."""
    from algosdk.transaction import (LogicSigAccount, LogicSigTransaction, PaymentTxn,
                                     assign_group_id, wait_for_confirmation)

    result, _, output = compile_source(tmp_path, '''
        import {LogicSig} from "libs/AVM.sol";
        contract Signature is LogicSig {
            function approve() public pure logicsig returns(bool) { return true; }
        }
    ''', backend=True)
    assert result.returncode == 0, result.stdout + result.stderr
    signature = LogicSigAccount(next(output.glob("Signature*.bin")).read_bytes())
    signature.sign(localnet.account.private_key)
    account = localnet.account
    params = localnet.algod.suggested_params()
    paid = PaymentTxn(account.address, params, account.address, 100_000, note=str(tmp_path).encode() + b"/0")
    signed = PaymentTxn(account.address, params, account.address, 0, note=str(tmp_path).encode() + b"/1")
    assign_group_id([paid, signed])
    txid = localnet.algod.send_transactions(
        [paid.sign(account.private_key), LogicSigTransaction(signed, signature)])
    assert wait_for_confirmation(localnet.algod, txid, 4)["confirmed-round"] > 0
