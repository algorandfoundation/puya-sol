"""Every function of the bundled libs/AVM.sol lowers to its AVM operation: a contract that calls each one compiles
without a single library body. The bodies are `require(false)` stubs, so a function added to the file without its
row in the compiler's table (AsaIntrinsics.cpp) would compile into a call that always reverts. The compiler cannot
refuse such a function itself: a libs/AVM.sol the user supplies may add helpers with bodies of their own (ctest
arc4-stdlib). ARC4.encode and ARC4.decode compile only in their nested shapes and have a ctest of their own."""
import re
from pathlib import Path

from framework.dual import compile_source

AVM_SOL = Path(__file__).resolve().parents[4] / "src" / "libs" / "AVM.sol"
ARGUMENT = {"uint64": "1", "uint8": "1", "uint256": "1", "bool": "false", "address": "address(0)", "bytes": '""',
            "string": '""'}


def library_functions():
    text = AVM_SOL.read_text()
    containers = [(m.start(), m.group(1), m.group(2)) for m in
                  re.finditer(r"^(library|abstract contract|contract) (\w+)", text, re.M)]
    functions = []
    for m in re.finditer(r"^\s+function (\w+)\(([^)]*)\)", text, re.M):
        kind, library = [(k, n) for start, k, n in containers if start < m.start()][-1]
        if kind == "library" and library != "ARC4":
            functions.append((library, m.group(1), [p.split()[0] for p in m.group(2).split(",") if p.strip()]))
    return functions


def test_every_library_function_lowers_to_its_operation(tmp_path):
    functions = library_functions()
    assert len(functions) > 60, functions
    libraries = sorted({library for library, _, _ in functions})
    calls = "\n".join(f"        {library}.{name}({', '.join(ARGUMENT[t] for t in types)});"
                      for library, name, types in functions)
    source = f"""
        import {{{', '.join(libraries)}}} from "libs/AVM.sol";
        contract CallsEveryFunction {{
            function callAll() external {{
{calls}
            }}
        }}"""
    result, roots, _ = compile_source(tmp_path, source)
    assert result.returncode == 0, result.stdout + result.stderr
    contract = next(root for root in roots if root.get("_type") == "Contract")
    bodies = sorted(method["member_name"] for method in contract["methods"]
                    if method["member_name"].startswith("__hostfn_"))
    assert not bodies, bodies
