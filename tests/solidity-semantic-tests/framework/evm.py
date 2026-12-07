"""Calls into --contract-abi evm programs: keccak selector in ApplicationArgs[0], one EVM ABI body in [1].

For tests whose contract needs 160-bit addresses (uint160(address), bytes20(address), abi.encodePacked(address), an
address packed beside other fields): under the ARC4 profile's algorand addresses those are compile errors.
"""
import re

from eth_abi import decode, encode

from .values import evm_selector, rpad

EVM = ["--contract-abi", "evm"]
RETURN_PREFIX = bytes.fromhex("151f7c75")


def signature_types(signature):
    """The parameter types of `f(t1,(t2,t3)[])`: what stands between the outer parentheses, split at the commas
    that are not inside a tuple. The members of a tuple type too: `(t1,t2)`."""
    inputs, types, depth, start = signature[signature.index("(") + 1:signature.rindex(")")], [], 0, 0
    for at, char in enumerate(inputs):
        depth += (char == "(") - (char == ")")
        if char == "," and depth == 0:
            types.append(inputs[start:at])
            start = at + 1
    return types + [inputs[start:]] if inputs else []


def evm_call_result(harness, app, signature, arguments=(), *, types=None, reverts=False,
                    extra_fee=40_000, budget_pool=8, **opts):
    """Submit `signature` with `arguments` EVM-encoded as `types` (default: parsed from the signature); a bytes
    address argument (20 bytes, or longer bytes whose low 20 are used) becomes its hex form. Returns the Result."""
    types = signature_types(signature) if types is None else list(types)
    arguments = ["0x" + arg[-20:].hex() if kind == "address" and isinstance(arg, (bytes, bytearray)) else arg
                 for kind, arg in zip(types, arguments, strict=True)]
    return harness.call_raw(app, evm_selector(signature), extra_args=(encode(types, arguments),),
                            extra_fee=extra_fee, budget_pool=budget_pool, expect_revert=reverts, **opts)


def return_data(result):
    """The bytes an evm-profile call returned: what follows the prefix in its last log, when that is the return log."""
    last = result.logs[-1] if result.logs else b""
    return last[4:] if last[:4] == RETURN_PREFIX else b""


def _decoded(signature, result, returns):
    """The return data decoded as `returns`; with no types the call must have returned no data."""
    data = return_data(result)
    if not returns:
        assert not data, (signature, "returns data where none is expected", data.hex())
        return ()
    assert result.logs and result.logs[-1][:4] == RETURN_PREFIX, (signature, result.logs[-1:])
    return decode(list(returns), data)


def evm_call(harness, app, signature, arguments=(), returns=("uint256",), *, reverts=False, **opts):
    """evm_call_result, then the EVM return decoded as `returns`; None when `reverts` (asserted by the harness)."""
    result = evm_call_result(harness, app, signature, arguments, reverts=reverts, **opts)
    return None if reverts else _decoded(signature, result, returns)


def evm_call_events(harness, app, signature, arguments=(), returns=("uint256",), **opts):
    """evm_call on a program built with `--events evm`: (the values, the call's event logs). An event log is the
    event's topics and data joined, as the EVM logs them."""
    result = evm_call_result(harness, app, signature, arguments, **opts)
    events = tuple(log for log in result.logs if log[:4] != RETURN_PREFIX)
    return _decoded(signature, result, returns), events


def abi_type(parameter):
    """The canonical type of a parameter of solc's JSON ABI: a tuple is spelled by its components,
    `(int64,int64)[]`."""
    kind = parameter["type"]
    if not kind.startswith("tuple"):
        return kind
    return "(" + ",".join(abi_type(member) for member in parameter["components"]) + ")" + kind[len("tuple"):]


def abi_signature(entry):
    """`name(type,...)` of a function, event or error entry of solc's JSON ABI: what its selector or topic hashes."""
    return entry["name"] + "(" + ",".join(abi_type(parameter) for parameter in entry["inputs"]) + ")"


def abi_entry(abi, name, kind="function", inputs=None):
    """The one entry of `kind` named `name` in a JSON ABI (the file `--output-evm-abi` writes); `inputs`, the
    canonical parameter types, picks an overload."""
    found = [entry for entry in abi if entry["type"] == kind and entry.get("name") == name
             and (inputs is None or [abi_type(parameter) for parameter in entry["inputs"]] == list(inputs))]
    assert len(found) == 1, (name, kind, inputs, [abi_signature(entry) for entry in found])
    return found[0]


def abi_call(harness, app, abi, name, arguments=(), *, inputs=None, **opts):
    """evm_call of the function `name` as its JSON ABI entry describes it: the selector of its signature, its
    arguments encoded by its input types, the return data decoded by its output types."""
    entry = abi_entry(abi, name, inputs=inputs)
    return evm_call(harness, app, abi_signature(entry), arguments,
                    tuple(abi_type(parameter) for parameter in entry["outputs"]), **opts)


def words(*items):
    """Bytes as a solc expectation line lists them: an int is one 32-byte word (a negative one its two's
    complement), a str is a string literal of at most 32 bytes padded on the right to one word (an empty one is a
    zero word), bytes stand as they are (`hex"..."`; `left(0x..)` is rpad of its bytes)."""
    parts = []
    for item in items:
        if isinstance(item, int):
            parts.append((item % (1 << 256)).to_bytes(32, "big"))
        elif isinstance(item, str):
            text = item.encode("latin-1")
            assert len(text) <= 32, item
            parts.append(text + bytes(32 - len(text)))
        else:
            parts.append(bytes(item))
    return b"".join(parts)


def replay_expectation_lines(harness, app, lines, *, extra_fee=40_000, budget_pool=8):
    """Makes the calls of solc expectation lines on an evm-profile program, in order. A line is (signature,
    calldata, returned) or (signature, calldata, returned, payment): calldata and returned are the items words()
    takes, as the line lists them after the signature and after `->`; `returned` is None when the line says FAILURE,
    and the call must then fail in the program. The calldata goes out as written: it need not be a valid encoding.
    The signature `()` sends the calldata without a selector, and without calldata it is the bare call that
    receive() or fallback() answers. Fails with the lines whose result differs."""
    differences = []
    for signature, calldata, returned, *payment in lines:
        assert isinstance(calldata, (tuple, list)) and isinstance(returned, (tuple, list, type(None))), signature
        data = (b"" if signature == "()" else evm_selector(signature)) + words(*calldata)
        options = {"allow_revert": True, "extra_fee": extra_fee, "budget_pool": budget_pool,
                   "payment_wei": payment[0] if payment else 0}
        result = (harness.call_raw(app, data[:4], extra_args=(data[4:],), **options) if data
                  else harness.call_bare(app, **options))
        got = return_data(result)
        if result.reverted and returned is not None:
            difference = f"fails ({result.failure}: {result.fail_message[:160]}); solc returns {words(*returned).hex()}"
        elif result.reverted and result.failure != "revert":
            difference = f"fails for another reason than the program ({result.failure}: {result.fail_message[:160]})"
        elif not result.reverted and returned is None:
            difference = "succeeds; solc reverts"
        elif not result.reverted and got != words(*returned):
            difference = f"returns {got.hex()}; solc returns {words(*returned).hex()}"
        else:
            continue
        differences.append(f"{signature}: {calldata}: {difference}")
    assert not differences, f"{len(differences)} of {len(lines)} lines differ from solc:\n" + "\n".join(differences)


_LIST_ITEM = re.compile(r'\s*(hex"[0-9a-fA-F]*"|"[^"]*"|[^,"]+?)\s*(?:,|$)')


def _expectation_items(text):
    """The items of a comma-separated list of an expectation line, as words() takes them."""
    items, at = [], 0
    while at < len(text):
        match = _LIST_ITEM.match(text, at)
        if not match:
            raise ValueError(f"not an expectation list: {text!r}")
        item, at = match.group(1), match.end()
        if item.startswith('hex"'):
            items.append(bytes.fromhex(item[4:-1]))
        elif item.startswith('"'):
            items.append(item[1:-1])
        elif item in ("true", "false"):
            items.append(int(item == "true"))
        elif re.fullmatch(r"left\(0x(?:[0-9a-fA-F]{2})+\)", item):
            items.append(rpad(bytes.fromhex(item[7:-1])))
        elif re.fullmatch(r"-?(?:0x[0-9a-fA-F]+|\d+)", item):
            items.append(int(item, 0))
        else:
            raise ValueError(f"expectation item not understood: {item!r}")
    return tuple(items)


def expectation_lines(source):
    """The lines replay_expectation_lines() takes, from the text of a solc semantic test: each `// f(types): calldata
    -> returned` line after `// ----`, in order. `-> FAILURE` is a call that must fail; the revert data a line lists
    after it is not kept. `// gas` lines are skipped. A line of another kind (a payment, an event, a library, a
    balance) is a ValueError: the caller ports such a test by hand."""
    lines = []
    for line in source.partition("// ----")[2].splitlines():
        if not line.strip() or line.startswith("// gas "):
            continue
        match = re.fullmatch(r"// (\w*\(.*?\))(?:: (.*?))? ->(?: (.*))?", line.rstrip())
        if not match or match.group(1).count("(") != match.group(1).count(")"):
            raise ValueError(f"expectation line not understood: {line!r}")
        signature, calldata, returned = match.groups()
        failure = returned is not None and re.match(r"FAILURE(?:,|$)", returned)
        lines.append((signature, _expectation_items(calldata or ""),
                      None if failure else _expectation_items(returned or "")))
    return lines


def upstream_test_cases(pattern):
    """The (test file, compile options) pairs of the solc semantic tests matching `pattern` under the tests folder,
    with an id each: every test under via-IR, and under the legacy pipeline too unless its settings say
    `compileViaYul: true`."""
    from .paths import TESTS_DIR
    cases, ids = [], []
    for path in sorted(TESTS_DIR.glob(pattern)):
        via_ir_only = re.search(r"^// compileViaYul: true$", path.read_text().partition("// ====")[2], re.MULTILINE)
        for name, options in (("via-ir", {}),) + (() if via_ir_only else (("legacy", {"via_yul_behavior": False}),)):
            cases.append((path.relative_to(TESTS_DIR).as_posix(), options))
            ids.append(f"{path.stem}-{name}")
    return {"argvalues": cases, "ids": ids}


def replay_upstream_test(harness, sol_path, *, extra_fee=100_000, budget_pool=12, **compile_options):
    """Deploys the contract of a solc semantic test under the EVM profile and makes the calls of the test's own
    expectation lines. `sol_path` is relative to the tests folder, as compile_and_deploy takes it."""
    from .paths import TESTS_DIR
    app = harness.compile_and_deploy(sol_path, extra_args=EVM, **compile_options)
    replay_expectation_lines(harness, app, expectation_lines((TESTS_DIR / sol_path).read_text()),
                             extra_fee=extra_fee, budget_pool=budget_pool)


def app_evm_address(app_id):
    """An app's EVM-profile address: its 8-byte id left-padded to 20 bytes, as hex."""
    return "0x" + (bytes(12) + app_id.to_bytes(8, "big")).hex()


def setup_frames(harness, *apps, extra_fee=400_000, budget_pool=12):
    """The reserved router case 0xfffffffe: each call creates an app's next missing frame app (8 in all)."""
    for app in apps:
        for _ in range(8):
            harness.call_raw(app, bytes.fromhex("fffffffe"), extra_args=(b"",),
                             extra_fee=extra_fee, budget_pool=budget_pool)
