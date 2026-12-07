"""Tests for the saltedCreate category."""
import re
import pytest

from framework.compile import CompileError

def test_prediction_example(harness):
    # By design, a compile error: type(C).creationCode: EVM bytecode does not describe the AVM application.
    # The full diagnostics: abi.encodePacked(address) (algorand addresses) can be reported first.
    with pytest.raises(CompileError) as error:
        harness.compile_and_deploy('saltedCreate/contracts/prediction_example.sol')
    assert re.search(r"type\(C\)\.creationCode", error.value.stdout + error.value.stderr)

def test_salted_create(harness):
    # By design, a compile error: new C{salt: ...}(...) (CREATE2): AVM application ids are assigned by the chain.
    with pytest.raises(CompileError, match=r"\(CREATE2\) is not supported"):
        harness.compile_and_deploy('saltedCreate/contracts/salted_create.sol')

def test_salted_create_with_value(harness):
    # By design, a compile error: new C{salt: ...}(...) (CREATE2): AVM application ids are assigned by the chain.
    with pytest.raises(CompileError, match=r"\(CREATE2\) is not supported"):
        harness.compile_and_deploy('saltedCreate/contracts/salted_create_with_value.sol')
