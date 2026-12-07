"""A modifier that runs the function's body more than once: `_; _;`, or `_` in a loop.

solc's two pipelines differ here. Legacy runs the body over the function's own slots: a parameter or result that
one run leaves is what the next run finds. IR calls the body afresh: each run gets the original arguments, and
the results the modifier itself was handed (the defaults). On both, the runs share the memory objects those refer
to, so a write through a parameter or result is seen by the next run.

Three failures:

- under legacy an unnamed value result was not kept: a run that fell off the end returned the default, where
  solc returns what the previous run returned (`returns (uint256) { if (first) return n; }`);
- under legacy an unnamed memory result was not kept either: it was a copy taken at the `return` statement;
- under IR a named array or struct result that one run pointed somewhere else (`r = x`) was what the next run
  started from, where solc starts every run from the modifier's input.

The results of such a function are now what the links of its modifier chain hand on: an unnamed value result is
the value its body received, and a memory result is a reference, which is the one form in which the runs share
an object.

Expected values are solc 0.8.38's on py-evm, per pipeline; 33 of the 45 calls differ between the two.
"""
import pytest

from framework.dual import compile_app, dual_call

SAME = object()

CASES = (  # signature, arguments, returned kinds, solc's results under IR, under legacy
    ('valueUnnamed(uint256)', [5], ('uint256',),
     [0], [5]),
    ('valueSigned(int8)', [5], ('int8',),
     [0], [5]),
    ('valueFlag()', [], ('bool',),
     [0], [1]),
    ('valueWord()', [], ('bytes4',),
     [0], [16909060]),
    ('valueTone()', [], ('uint8',),
     [0], [2]),
    ('valuePair(uint256)', [5], ('uint256', 'bool'),
     [0, 0], [5, 1]),
    ('valueBesideNamed(uint256)', [5], ('uint256', 'uint256'),
     [0, 0], [5, 6]),
    ('valueBesideMemory(uint256[])', [[1, 2, 3]], ('uint256[]', 'uint256'),
     [[], 0], [[1, 2, 3], 7]),
    ('valueInLoop(uint256,uint256)', [5, 0], ('uint256',),
     [0], SAME),
    ('valueInLoop(uint256,uint256)', [5, 1], ('uint256',),
     [5], SAME),
    ('valueInLoop(uint256,uint256)', [5, 3], ('uint256',),
     [0], [5]),
    ('unnamedArray(uint256[])', [[1, 2, 3]], ('uint256[]',),
     [[]], [[1, 2, 3]]),
    ('unnamedBytes(bytes)', [b'ABC'], ('bytes',),
     [b''], [b'ABC']),
    ('unnamedStruct(uint256)', [4], ('(uint256,uint256)',),
     [[0, 0]], [[4, 5]]),
    ('unnamedMixed(uint256[])', [[1, 2, 3]], ('uint256[]', 'uint256', 'uint256[]'),
     [[], 0, []], [[1, 2, 3], 7, [1, 2, 3]]),
    ('namedValue(uint256)', [5], ('uint256',),
     [0], [5]),
    ('namedCounter(uint256)', [0], ('uint256',),
     [0], [1]),
    ('namedArray(uint256[])', [[1, 2, 3]], ('uint256[]',),
     [[]], [[1, 2, 3]]),
    ('namedNew(uint256)', [2], ('uint256[]',),
     [[]], [[0, 0]]),
    ('namedBytes(bytes)', [b'ABC'], ('bytes',),
     [b''], [b'ABC']),
    ('namedString()', [], ('string',),
     [''], ['abc']),
    ('namedStruct(uint256)', [5], ('(uint256,uint256)',),
     [[0, 0]], [[5, 6]]),
    ('namedMember(uint256)', [5], ('(uint256,uint256)',),
     [[5, 0]], SAME),
    ('namedFixedElement(uint256)', [5], ('uint256[2]',),
     [[0, 5]], SAME),
    ('namedElement(uint256[])', [[1, 2, 3]], ('uint256[]',),
     [[]], [[9, 2, 3]]),
    ('writeThenPoint(uint256)', [5], ('(uint256,uint256)',),
     [[5, 0]], [[7, 8]]),
    ('pointThenWrite(uint256)', [5], ('(uint256,uint256)',),
     [[0, 0]], [[5, 8]]),
    ('secondRunWrites(uint256)', [5], ('(uint256,uint256)',),
     [[0, 5]], [[7, 5]]),
    ('resultAliasesParameter(uint256[])', [[1, 2, 3]], ('uint256[]',),
     [[]], [[9, 2, 3]]),
    ('parameterPointed(uint256[])', [[1, 2, 3]], ('uint256[]',),
     [[2, 2, 3]], [[6]]),
    ('parameterWrittenThenPointed(uint256[])', [[1, 2, 3]], ('uint256[]',),
     [[7, 2, 3]], [[0]]),
    ('parameterWritten(uint256[])', [[1, 2, 3]], ('uint256[]',),
     [[3, 2, 3]], SAME),
    ('writtenBetween(uint256[])', [[1, 2, 3]], ('uint256[]',),
     [[]], [[99, 2, 3]]),
    ('writtenBetweenBoth(uint256[])', [[1, 2, 3]], ('uint256[]',),
     [[99, 22, 3]], SAME),
    ('inLoop(uint256[],uint256)', [[1, 2, 3], 0], ('uint256[]',),
     [[]], SAME),
    ('inLoop(uint256[],uint256)', [[1, 2, 3], 1], ('uint256[]',),
     [[1, 2, 3]], SAME),
    ('inLoop(uint256[],uint256)', [[1, 2, 3], 3], ('uint256[]',),
     [[]], [[3, 2, 3]]),
    ('inLoopUnnamed(uint256[],uint256)', [[1, 2, 3], 0], ('uint256[]',),
     [[]], SAME),
    ('inLoopUnnamed(uint256[],uint256)', [[1, 2, 3], 1], ('uint256[]',),
     [[1, 2, 3]], SAME),
    ('inLoopUnnamed(uint256[],uint256)', [[1, 2, 3], 3], ('uint256[]',),
     [[]], [[3, 2, 3]]),
    ('fourRuns(uint256[])', [[1, 2, 3]], ('uint256[]', 'uint256'),
     [[], 1], [[1, 2, 3], 4]),
    ('innerArgument(uint256[])', [[1, 2, 3]], ('uint256[]',),
     [[99, 2, 3]], [[99, 0]]),
    ('stopped(uint256[],bool)', [[1, 2, 3], True], ('uint256[]',),
     [[1, 12, 3]], SAME),
    ('stopped(uint256[],bool)', [[1, 2, 3], False], ('uint256[]',),
     [[99, 22, 3]], SAME),
    ('viaInternal(uint256)', [2], ('uint256[]', 'uint256', 'uint256'),
     [[], 0, 0], [[0, 0], 2, 2]),
)


def test_a_repeated_body_finds_what_solc_leaves_it(harness, via_ir, profile, call_values):
    app = harness.deploy(compile_app(harness, "repeated_body_results", via_ir, profile), "RepeatedBodyResults")
    wrong = []
    for sig, args, kinds, ir, legacy in CASES:
        expected = ir if via_ir or legacy is SAME else legacy
        got = call_values(app, sig, args, kinds)
        if got != expected:
            wrong.append((sig, args, got, expected))
    assert not wrong, wrong


CALLDATA = bytes.fromhex("0a0b0c0d0e0f")  # no function's selector: the fallback gets all six bytes
RETURN_PREFIX = bytes.fromhex("151f7c75")


@pytest.mark.parametrize(("contract", "under_ir", "under_legacy"), [
    ("RepointedTwice", ("0b0c0d0e0f", 20), ("0c0d0e0f", 21)),
    ("RepointedFourTimes", ("0b0c0d0e0f", 40), ("0e0f", 46)),
], ids=["two-runs", "four-runs"])
def test_a_repointed_fallback_parameter_is_where_the_last_run_left_it(harness, via_ir, profile, contract, under_ir,
                                                                     under_legacy):
    """A fallback sets the coordinates of its calldata parameter itself. Under legacy the chain's entry sets them
    once and every layer hands them on, so a run starts where the last one left `data`; under IR every run starts
    from the whole calldata. Values: solc 0.8.38 on py-evm, calldata 0x0a0b0c0d0e0f (`total` adds each run's first
    byte)."""
    artifacts = compile_app(harness, "repointed_fallback_parameter", via_ir, profile)
    app = harness.deploy(artifacts, contract)
    result = harness.call_raw(app, CALLDATA[:4], extra_args=(CALLDATA[4:],))
    assert result.logs and result.logs[-1].startswith(RETURN_PREFIX)
    returned, total = under_ir if via_ir else under_legacy
    assert result.logs[-1][len(RETURN_PREFIX):].hex() == returned
    assert dual_call(harness, app, profile, "total()")[0] == total
