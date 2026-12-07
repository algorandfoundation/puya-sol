"""Errors name the source they come from: an error without a location of its own (an internal error, a size
limit) takes the statement or contract being lowered, and a user function that takes the name of a method puya-sol
adds is refused at the function."""
import re

import pytest

from framework.dual import compile_source


def output_of(tmp_path, source, *extra):
    result, _, _ = compile_source(tmp_path, source, extra=extra)
    return result.returncode, result.stdout + result.stderr


def test_a_generated_method_name_is_refused_at_the_function(tmp_path):
    """The EVM profile always adds `__dummy` (the bare create that publishes ARC-56); the ARC-4 profile adds it only
    to a contract without public functions, so a public `__dummy` is the user's there."""
    source = "contract C {\n    function __dummy() external {}\n}\n"
    code, output = output_of(tmp_path, source, "--contract-abi", "evm")
    assert code != 0
    assert re.search(r"Main\.sol:3 error: member '__dummy' is defined twice", output), output
    (tmp_path / "arc4").mkdir()
    code, output = output_of(tmp_path / "arc4", source)
    assert code == 0, output


@pytest.mark.parametrize("statement", ["ufixed8x1 a = 0.5; a;", "return abi.encode(s).length;"])
def test_an_error_without_a_location_takes_where_the_lowering_is(tmp_path, statement):
    """A type with no AVM mapping and solc's own exception for an array too large: both named a file and a line
    nowhere. They come from the analysis of the program, which takes the contract's line (2)."""
    source = ("contract C {\n    uint256[2**27] s;\n    function f() external view returns (uint256) {\n        "
              + statement + "\n        return 1;\n    }\n}\n")
    code, output = output_of(tmp_path, source)
    assert code != 0
    errors = [text for text in output.splitlines() if " error: " in text or text.startswith("error: ")]
    assert errors and re.match(r".*Main\.sol:\d+ error: ", errors[0]), output
