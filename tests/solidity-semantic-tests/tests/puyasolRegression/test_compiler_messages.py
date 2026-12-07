"""What the compiler says: a message that names what is refused and what a token does, a warning only where the
program differs from the EVM, and an acknowledged divergence recorded in puya-sol.log instead of printed again."""
from framework.dual import compile_source

OUTCOME = ("--allow-divergence", "low-level-call-outcome")


def output_of(tmp_path, source, *extra):
    result, _, out = compile_source(tmp_path, source, extra=extra)
    return result.returncode, result.stdout + result.stderr, out


def test_nothing_to_build_says_why(tmp_path):
    code, output, _ = output_of(tmp_path, "interface I { function f() external; }\n")
    assert code != 0 and "nothing to build: the sources declare no deployable contract" in output, output


def test_the_delegatecall_token_says_the_call_fails_when_it_runs(tmp_path):
    source = "contract C { function f(address a) external returns (bool ok) { (ok, ) = a.delegatecall(\"\"); } }\n"
    code, output, _ = output_of(tmp_path, source)
    assert code != 0 and "compiles it anyway, and the program then fails when it reaches it" in output, output


def test_a_call_gas_operand_needs_no_token_and_a_limit_warns(tmp_path):
    source = """contract C {
        function all(address a) external returns (bool ok) { assembly { ok := call(gas(), a, 0, 0, 0, 0, 0) } }
        function some(address a) external returns (bool ok) { assembly { ok := call(5000, a, 0, 0, 0, 0, 0) } }
    }
    """
    code, output, _ = output_of(tmp_path, source, *OUTCOME)
    assert code == 0, output
    assert "gasleft()" not in output
    assert output.count("[allowed AVM adaptation: call option gas]") == 1, output


def test_the_gas_operand_of_every_call_builtin_needs_no_token(tmp_path):
    """`delegatecall` compiles with its own tokens; `callcode` is refused for itself only."""
    source = """contract C {
        function d(address a) external returns (bool ok) { assembly { ok := delegatecall(gas(), a, 0, 0, 0, 0) } }
        function c(address a) external returns (bool ok) { assembly { ok := callcode(gas(), a, 0, 0, 0, 0, 0) } }
    }
    """
    tokens = ("--contract-abi", "evm", "--allow-divergence", "delegatecall", *OUTCOME)
    code, output, _ = output_of(tmp_path, source, *tokens)
    assert "gasleft()" not in output and "callcode" in output, output
    code, output, _ = output_of(tmp_path, source.replace("callcode(gas()", "call(gas()"), *tokens)
    assert code == 0 and "gasleft()" not in output, output


def test_a_precompile_staticcall_is_not_warned_of(tmp_path):
    source = """contract C {
        function f() external view returns (bytes32 h) {
            assembly { mstore(0, 7) pop(staticcall(gas(), 2, 0, 32, 0, 32)) h := mload(0) }
        }
        function g(bytes memory d) external view returns (bool ok, bytes memory r) {
            (ok, r) = address(2).staticcall(d);
        }
    }
    """
    code, output, _ = output_of(tmp_path, source)
    assert code == 0 and "[allowed AVM adaptation: staticcall]" not in output, output


def test_codehash_names_what_is_supported(tmp_path):
    code, output, _ = output_of(tmp_path, "contract C { function f(address a) external view returns (bytes32) "
                                          "{ return a.codehash; } }\n")
    assert code != 0 and "supported for this contract, the zero address and a precompile address only" in output


def test_an_amount_in_ether_units_warns(tmp_path):
    source = """contract C {
        function big(address payable a) external { a.transfer(1 ether); }
        function small(address payable a) external { a.transfer(5); }
        function pay(address a) external { (bool ok, ) = a.call{value: 2 gwei}(""); ok; }
    }
    """
    code, output, _ = output_of(tmp_path, source, *OUTCOME)
    assert code == 0, output
    assert output.count("this amount is written in ether units") == 2, output


def test_an_acknowledged_divergence_goes_to_the_log(tmp_path):
    source = "contract C { function f() external payable returns (uint256) { return msg.value; } }\n"
    code, output, out = output_of(tmp_path, source)
    assert code == 0 and "[allowed AVM adaptation: msg.value]" in output and "msg-value-units acknowledges it" in output
    (tmp_path / "acknowledged").mkdir()
    code, output, out = output_of(tmp_path / "acknowledged", source, "--allow-divergence", "msg-value-units")
    assert code == 0 and "msg.value" not in output, output
    assert "note: [allowed AVM adaptation: msg.value]" in (out / "puya-sol.log").read_text()
