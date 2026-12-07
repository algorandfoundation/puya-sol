"""What a repeated body finds in its parameters (`_; _;`, or `_` in a loop), and calldata the body re-assigns.

solc's legacy pipeline hands a parameter that one run re-assigns to the next run; IR hands every run the
argument. test_repeated_body_results.py holds the results and the memory parameters of functions; these are the
parameters it does not hold.

Three failures:

- a calldata array parameter that the body re-assigns (`p = p[1:]`) failed at run time, with or without a
  modifier, in a function that holds its calldata as coordinates (one with a calldata result, or assembly that
  reads `p.length`): the body read the parameter through a local whose coordinates were never set;
- under legacy, a calldata parameter held as coordinates that one run re-assigned was not what the next run
  found;
- under IR, an array parameter of a constructor that one run pointed somewhere else was what the next run
  started from.

Expected values are solc 0.8.38's on py-evm, per pipeline; 25 of the 33 calls differ between the two.
"""
from framework.dual import compile_app

SAME = object()

CASES = (  # signature, arguments, returned kinds, solc's results under IR, under legacy
    ('calldataArray(uint256[])', [[1, 2, 3]], ('uint256',),
     [1], [12]),
    ('calldataBytes(bytes)', [b'ABC'], ('bytes',),
     [b'A'], [b'AB']),
    ('calldataStruct((uint256,uint256),(uint256,uint256))', [[1, 2], [3, 4]], ('uint256',),
     [1], [13]),
    ('calldataResult(uint256[])', [[1, 2, 3]], ('uint256[]',),
     [[1, 2, 3]], [[2, 3]]),
    ('calldataResultBytes(bytes)', [b'ABC'], ('bytes',),
     [b'ABC'], [b'BC']),
    ('calldataResultString(string)', ['abc'], ('string',),
     ['abc'], ['bc']),
    ('calldataResultFirst(bytes)', [b'ABC'], ('bytes',),
     [b'ABC'], [b'BC']),
    ('calldataResultUnnamed(bytes)', [b'ABC'], ('bytes',),
     [b'ABC'], [b'BC']),
    ('calldataResultStruct((uint256,uint256),(uint256,uint256))', [[1, 2], [3, 4]], ('(uint256,uint256)',),
     [[1, 2]], [[3, 4]]),
    ('calldataInternal(uint256[])', [[1, 2, 3]], ('uint256',),
     [1], [2]),
    ('calldataLength(uint256[])', [[1, 2, 3]], ('uint256',),
     [3], [32]),
    ('resliced(uint256[])', [[1, 2, 3]], ('uint256[]',),
     [[1, 2, 3]], SAME),
    ('reslicedFirst(uint256[])', [[1, 2, 3]], ('uint256[]',),
     [[2, 3]], SAME),
    ('reslicedLength(uint256[])', [[1, 2, 3]], ('uint256', 'uint256'),
     [2, 2], SAME),
    ('structParameter((uint256,uint256))', [[1, 2]], ('uint256',),
     [1], [17]),
    ('fixedParameter(uint256[2])', [[1, 2]], ('uint256',),
     [1], [17]),
    ('nestedParameter(uint256[][])', [[[1], [2, 3]]], ('uint256',),
     [2], [23]),
    ('storageParameter()', [], ('uint256',),
     [1], [12]),
    ('libraryParameter(uint256[])', [[1, 2, 3]], ('uint256',),
     [1], [17]),
    ('innerValue(uint256)', [5], ('uint256',),
     [10], [20]),
    ('assemblyResult()', [], ('uint256',),
     [0], [5]),
    ('assemblyParameter(uint256)', [5], ('uint256',),
     [5], [57]),
    ('assemblyPointer(uint256[],uint256[])', [[1, 2, 3], [4, 5]], ('uint256',),
     [1], [14]),
)
BUILT = (  # contract, constructor arguments, getter calls, solc's values under IR, under legacy
    ('RepeatedConstructor', [7, [4, 5], [6, 9]], (('total()', []), ('kept(uint256)', [0]), ('kept(uint256)', [1]), ('kept(uint256)', [2]), ('kept(uint256)', [3])),
     [14, 4, 6, 4, 6], [107, 4, 6, 0, 1]),
    ('RepeatedConstructorWrites', [[4, 5]], (('kept(uint256)', [0]), ('kept(uint256)', [1])),
     [4, 9], [4, 0]),
    ('RepeatedDerived', [[4, 5]], (('kept(uint256)', [0]), ('kept(uint256)', [1]), ('kept(uint256)', [2])),
     [4, 4, 4], [4, 0, 4]),
)


def test_a_repeated_body_finds_the_parameters_solc_leaves_it(harness, via_ir, profile, call_values):
    app = harness.deploy(compile_app(harness, "repeated_body_parameters", via_ir, profile), "RepeatedBodyParameters")
    wrong = []
    for sig, args, kinds, ir, legacy in CASES:
        expected = ir if via_ir or legacy is SAME else legacy
        got = call_values(app, sig, args, kinds)
        if got != expected:
            wrong.append((sig, args, got, expected))
    assert not wrong, wrong


def test_a_repeated_constructor_body_finds_the_parameters_solc_leaves_it(harness, via_ir, profile, call_values):
    artifacts = compile_app(harness, "repeated_body_parameters", via_ir, profile)
    wrong = []
    for contract, arguments, calls, ir, legacy in BUILT:
        app = harness.deploy(artifacts, contract, ctor_args=arguments)
        expected = ir if via_ir or legacy is SAME else legacy
        got = [call_values(app, sig, args, ("uint256",))[0] for sig, args in calls]
        if got != expected:
            wrong.append((contract, got, expected))
    assert not wrong, wrong
