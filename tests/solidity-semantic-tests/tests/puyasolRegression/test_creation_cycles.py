"""A contract that creates itself through a public library function.

solc forbids a contract that creates itself, directly or through other contracts. Through a public library function
it compiles there, because the library is deployed on its own and called. This compiler builds a public library
function into the contract that calls it unless the library is linked, and a program holds the programs of the
contracts it creates: such a contract would have to hold itself, and the backend refuses it ("cyclical program
reference"). The compiler warns beforehand, naming the library functions on the cycle and the libraries to link.
"""
import pytest

from framework.dual import compile_source

ITSELF = """
library Maker { function make() public returns (address) { return address(new A()); } }
contract A { function f() external returns (address) { return Maker.make(); } }
"""
EACH_OTHER = """
library MakeB { function make() public returns (address) { return address(new B()); } }
library MakeA { function make() public returns (address) { return address(new A()); } }
contract A { function f() external returns (address) { return MakeB.make(); } }
contract B { function g() external returns (address) { return MakeA.make(); } }
"""


@pytest.mark.parametrize("source, steps, libraries", [
    (ITSELF, "A creates A in Maker.make", ("Maker",)),
    (EACH_OTHER, "A creates B in MakeB.make, B creates A in MakeA.make", ("MakeA", "MakeB")),
], ids=["itself", "each-other"])
def test_a_contract_that_would_hold_its_own_program(tmp_path, source, steps, libraries):
    (tmp_path / "inlined").mkdir()
    result, _, _ = compile_source(tmp_path / "inlined", source, backend=True)
    output = result.stdout + result.stderr
    assert result.returncode != 0 and "cyclical program reference" in output
    assert f"contract A would hold its own program: {steps}." in output
    assert "with --delegatable --delegate-calls" + "".join(f" --link-library {name}" for name in libraries) in output
    (tmp_path / "linked").mkdir()
    flags = [flag for name in libraries for flag in ("--link-library", name)]
    linked, _, _ = compile_source(tmp_path / "linked", source, backend=True, extra=("--delegatable", "--delegate-calls", *flags))
    assert linked.returncode == 0, linked.stderr[-2000:]
    assert "would hold its own program" not in linked.stdout + linked.stderr
