"""Helpers for tests that run one contract under both ABI profiles (--contract-abi arc4 / evm) and compare."""
import json
import re
import subprocess

from .evm import evm_call, evm_call_result, signature_types
from .paths import COMPILER, PUYA
from .values import as_bytes, as_int, as_signed_int


def dual_call(harness, app, profile, sig, args=(), returns=("uint256",), *, reverts=False, extra_fee=40_000,
              budget_pool=8, signed=False, types=None, raw=False, **opts):
    """Call `sig` under `profile` and return its values: EVM-decoded as `returns`, or the ARC4 return normalised to
    bytes (bytes* kinds), ints (int* kinds signed when `signed`), str (string) and tuples of those (arrays and
    structs), which is what the EVM decoding gives. None when `reverts`; () when `returns` is empty; the Result
    itself when `raw`. The ARC4 call takes no budget pool; `types` overrides the EVM parameter types."""
    if profile == "evm":
        if raw:
            return evm_call_result(harness, app, sig, args, types=types, reverts=reverts, extra_fee=extra_fee,
                                   budget_pool=budget_pool, **opts)
        return evm_call(harness, app, sig, args, returns, types=types, reverts=reverts, extra_fee=extra_fee,
                        budget_pool=budget_pool, **opts)
    result = harness.call(app, sig, *args, extra_fee=extra_fee, expect_revert=reverts, **opts)
    if raw:
        return result
    if reverts:
        return None
    if not returns:
        return ()
    values = (result.abi_return,) if len(returns) == 1 else result.abi_return
    return tuple(_arc4_value(kind, value, signed) for kind, value in zip(returns, values, strict=True))


def _arc4_value(kind, value, signed):
    if kind.endswith("]"):
        return tuple(_arc4_value(kind[:kind.rindex("[")], item, signed) for item in value)
    if kind.startswith("("):
        return tuple(_arc4_value(member, item, signed)
                     for member, item in zip(signature_types(kind), value, strict=True))
    if kind == "string":
        return value if isinstance(value, str) else as_bytes(value).decode()
    if kind.startswith("bytes"):
        return as_bytes(value)
    return as_signed_int(value) if signed and kind.startswith("int") else as_int(value)


def call_return(harness, app, sig, *args, extra_fee=20_000):
    """The ABI return of an ARC4 call that must succeed."""
    return harness.call(app, sig, *args, extra_fee=extra_fee).abi_return


def invoke(harness, app, profile, signature, arguments=(), returns=("uint256",), *, reverts=False):
    """dual_call at the default fee (40,000) and EVM budget pool (8), unsigned ARC4 ints."""
    return dual_call(harness, app, profile, signature, arguments, returns, reverts=reverts)


def compile_app(harness, source, via_ir, profile, evm_routes=False):
    """Compile puyasolRegression/contracts/<source>.sol under `profile`; evm_routes: ARC-4 callees that take EVM
    calldata from .call(abi.encode*(...))."""
    return harness.compile("puyasolRegression/contracts/" + source + ".sol",
                           via_yul_behavior=via_ir, extra_args=["--contract-abi", profile]
                           + (["--evm-calldata-routes"] if evm_routes and profile == "arc4" else []))


def compile_source(tmp_path, source, *, backend=False, extra=()):
    """Run the compiler on `source` (a pragma is prepended) as tmp_path/Main.sol; frontend only unless `backend`.
    Returns (CompletedProcess, the AWST roots or [], the output dir)."""
    path = tmp_path / "Main.sol"
    path.write_text("pragma solidity ^0.8.20;\n" + source)
    output = tmp_path / "output"
    result = subprocess.run([str(COMPILER), "--source", str(path), "--import-path", str(tmp_path),
                             "--output-dir", str(output), "--puya-path", str(PUYA),
                             *([] if backend else ["--no-puya"]), *extra],
                            text=True, capture_output=True, timeout=180)
    roots = json.loads((output / "awst.json").read_text()) if (output / "awst.json").exists() else []
    return result, roots, output


def body_method(methods, function):
    """The method of `methods` (AWST ContractMethods) that holds the body of `function`: the private carrier
    `<function>__impl_<id>` its ABI entry forwards to (under ARC-4 every non-payable function has one), else the
    function's own method."""
    carrier = re.compile(re.escape(function) + r"__impl_\d+")
    carriers = [method for method in methods if carrier.fullmatch(method["member_name"])]
    assert len(carriers) <= 1, [method["member_name"] for method in carriers]
    return carriers[0] if carriers else next(method for method in methods if method["member_name"] == function)


def awst_nodes(value):
    """Every AWST node (dict) under `value`, depth first."""
    if isinstance(value, dict):
        yield value
        for child in value.values():
            yield from awst_nodes(child)
    elif isinstance(value, list):
        for child in value:
            yield from awst_nodes(child)


_SHARED_ID, _SHARED_REFERENCE = "_$%!#ID", "_$%!#REF"


def awst_expanded(value):
    """`value` (the roots of an awst.json) with every shared node written out at each place that refers to it: the
    file holds a shared node once, under an id, and a reference at its other places."""
    shared = {node[_SHARED_ID]: node for node in awst_nodes(value) if _SHARED_ID in node}

    def expand(node):
        if isinstance(node, dict):
            if set(node) == {_SHARED_REFERENCE}:
                return expand(shared[node[_SHARED_REFERENCE]])
            return {key: expand(child) for key, child in node.items() if key != _SHARED_ID}
        return [expand(child) for child in node] if isinstance(node, list) else node

    return expand(value)
