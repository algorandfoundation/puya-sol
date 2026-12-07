"""A constant's initializer is part of every body that reads the constant.

The compiler puts a constant's initializer wherever the constant is read, and its analysis of a body stopped at the
constant's name: what the initializer does to memory was not counted for the program. With
`bytes constant DATA = abi.encodeWithSignature(SIGNATURE, ARGUMENT)` (the signature a string constant) and

    bytes memory d = DATA; uint256[] memory a = new uint256[](n); return a[0] + d.length;

a program built with `--codegen legacy` returned
5255700004160912415221089506579300868824386000671818428738614921845583275632 where solc returns 100: the legacy
pipeline hashes the signature from a copy above the free-memory pointer, the array was allocated over that copy and
not cleared, and `a[0]` kept five bytes of the signature. With the encoding written in the body the array is cleared.
A packed encoding in a constant has the second effect of the same cause: legacy advances the free-memory pointer by
its exact size, the words of a later array are not 32-byte aligned, and the program read them with the reader for
aligned words, which cannot take a word that crosses a 4,096-byte page.

Each contract of the fixture reads such a constant in one way: its own, a base's by name, a library's, a file-level
one, a constant that reads the constant, a hash of that one, twice, in a modifier's argument, in an internally
called function, in a state-variable initializer. `EncodingInBody` holds the same encodings in its body.

Expected values are solc 0.8.38's on py-evm, the same under both pipelines.
"""
import pytest

from framework.dual import awst_expanded, awst_nodes, compile_app, compile_source, invoke

SOURCE = "constant_initializer_facts"
CONTROL = "EncodingInBody"
G = "g(uint256)"
CALLS = {  # contract: (signature, arguments, value)
    CONTROL: ((G, (1,), 100), (G, (3,), 100), ("span(uint256)", (130,), 2137)),
    "OwnConstant": ((G, (1,), 100), (G, (3,), 100)),
    "BaseConstantByName": ((G, (1,), 100), (G, (3,), 100)),
    "LibraryConstant": ((G, (1,), 100), (G, (3,), 100)),
    "FileConstant": ((G, (1,), 100), (G, (3,), 100)),
    "ConstantOfConstant": ((G, (1,), 100), (G, (3,), 100)),
    "HashOfConstant": ((G, (1,), 967), (G, (3,), 967)),
    "ConstantTwice": ((G, (1,), 200), (G, (3,), 200)),
    "PackedConstant": ((G, (1,), 40), (G, (3,), 40), ("span(uint256)", (130,), 2137)),
    "ConstantInModifierArgument": ((G, (1,), 1), (G, (3,), 3)),
    "ConstantInInternalCall": ((G, (1,), 100), (G, (3,), 100)),
    "ConstantInInitializer": (("seen()", (), 100),),
}
# The programs whose `g` allocates an array after reading the constant with the signature encoding.
SIGNATURE_READERS = ("OwnConstant", "BaseConstantByName", "LibraryConstant", "FileConstant", "ConstantOfConstant",
                     "HashOfConstant", "ConstantTwice", "ConstantInModifierArgument", "ConstantInInternalCall")


@pytest.mark.parametrize("contract", CALLS)
def test_program_that_reads_a_constant_returns_what_solc_returns(harness, via_ir, profile, contract):
    app = harness.deploy(compile_app(harness, SOURCE, via_ir, profile), contract)
    for signature, arguments, value in CALLS[contract]:
        assert invoke(harness, app, profile, signature, arguments) == (value,), (contract, signature, arguments)


def clears_allocations(roots, name):
    """Whether the program of contract `name` calls the routine that clears a fresh allocation."""
    contract = next(root for root in roots if root.get("_type") == "Contract" and root["name"] == name)
    return any(node.get("_type") == "SubroutineCallExpression" and node["target"].get("_type") == "SubroutineID"
               and node["target"]["target"].split(".")[0] == "__puyasol_memory_zero"
               for node in awst_nodes(contract["methods"]))


def test_program_that_reads_a_constant_has_the_memory_facts_of_its_initializer(harness, via_ir, profile):
    """A program clears the arrays it allocates when something it runs can have written above the free-memory
    pointer. Reading the constant runs the same encoding as writing the encoding in the body does."""
    compile_app(harness, SOURCE, via_ir, profile)
    roots = awst_expanded(harness.awst())
    in_body = clears_allocations(roots, CONTROL)
    assert in_body or via_ir, "legacy: the copy of the signature dirties the memory the array takes"
    for name in SIGNATURE_READERS:
        assert clears_allocations(roots, name) == in_body, name


def test_library_named_as_a_value_in_a_constant_is_built(tmp_path):
    """`address(L)` is the library's application under --delegatable, so a program that reads a constant holding it
    needs the library's program: also when the library and the constant are declared in an imported file, where
    the compile stopped with "a built program refers to `L`, which was not selected as a program". With
    `return address(L)` in the body the library is built."""
    (tmp_path / "Lib.sol").write_text(
        "pragma solidity ^0.8.20;\n"
        "library L { function twice(uint256 x) public pure returns (uint256) { return 2 * x; } }\n"
        "address constant LIBRARY = address(L);\n")
    result, roots, _ = compile_source(
        tmp_path, 'import "./Lib.sol";\n'
        "contract C { function where() external pure returns (address) { return LIBRARY; } }\n",
        extra=("--delegatable", "--delegate-calls",))
    assert result.returncode == 0, result.stdout + result.stderr
    assert {"C", "L"} <= {root["name"] for root in roots if root.get("_type") == "Contract"}
