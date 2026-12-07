"""Six valid inputs the compiler refused; each now compiles and gives solc's value.

- a library function named `max`, `min`, `name` or `interfaceId` used as a function value: taken for a member of
  `type(T)` ("unsupported runtime member access '.max'");
- `abi.decode(data, ())`: "deserialization failed: 'types'";
- `event E(uint256 a, uint256, uint256 _1)`: the unnamed parameter was named `_1` too ("fields are not unique");
- an address literal with underscores: "Invalid AWST integer";
- a bound library function named without a call (`a.double;`): "unsupported runtime member access '.double'";
- an immutable whose name is longer than 64 bytes: "state key constant exceeds 64 bytes".
Expected values are solc 0.8.38's on py-evm, the same on both pipelines.

Each input stands for a family, covered by valid_input_families.sol: a member is what its base makes it, not what
it is called (library functions named like the members of arrays, addresses and `abi`); any function that is named
and not called has no value (`arr.pop;`, `bytes.concat;`, `new C;`); encodings of nothing are empty. A name that
becomes an AVM key is shortened when it is the compiler's own (an immutable's cell), and also when a deployer has to
know it (a child program's box), with a warning that names the box.
"""
from framework.dual import compile_app, compile_source, dual_call

LONG = "anImmutableWhoseNameIsLongerThanTheSixtyFourBytesAGlobalStateKeyMayHave"


def test_six_valid_inputs_compile_and_run(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "valid_inputs_that_failed", via_ir, profile), "ValidInputsThatFailed")
    call = lambda sig, args=(), returns=("uint256",): dual_call(harness, app, profile, sig, args, returns)
    assert call("functionValues(uint256,uint256)", (3, 9), ("uint256",) * 4) == (9, 3, 4, 5)
    assert call("decodeNothing(bytes)", (bytes.fromhex("1234"),)) == (2,)
    assert call("emitUnnamed(uint256)", (5,)) == (8,)
    assert call("literalAddress()") == (1,)
    assert call("boundName(uint256)", (21,)) == (42,)
    assert call("longNames()") == (4142,)
    assert call(LONG + "()") == (41,)
    assert call(LONG + "Too()") == (42,)


def test_the_families_of_those_inputs(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "valid_input_families", via_ir, profile), "ValidInputFamilies")
    call = lambda sig, args=(): dual_call(harness, app, profile, sig, args)
    assert call("names(uint256)", (5,)) == (585,)
    assert call("namedNotCalled(uint256)", (21,)) == (122,)
    assert call("namedNotCalled(uint256)", (21,)) == (222,)
    assert call("encodingsOfNothing()") == (40000,)


def test_a_child_program_box_name_over_64_bytes_is_cut_with_a_warning(tmp_path):
    source = "contract {0} {{ uint256 public v = 7; }}\ncontract C {{ function t() external returns (uint256) {{ return new {0}().v(); }} }}"
    result, roots, _ = compile_source(tmp_path, source.format("A" * 60), extra=["--child-programs-via-box"])
    assert result.returncode == 0 and roots, result.stderr[-400:]
    assert f'goes in the box "__cp_{"A" * 59}"' in result.stdout + result.stderr
    result, roots, _ = compile_source(tmp_path, source.format("A" * 59), extra=["--child-programs-via-box"])
    assert result.returncode == 0 and roots, result.stderr[-400:]
    assert "goes in the box" not in result.stdout + result.stderr
