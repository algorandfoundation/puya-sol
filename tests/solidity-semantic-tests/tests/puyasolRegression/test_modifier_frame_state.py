"""What the layers of a function under modifiers share, beyond what its body assigns.

solc's legacy pipeline compiles a function and its modifiers into one frame: a parameter or result assigned
anywhere in it is what every later step finds. IR makes one function per layer (each modifier, then the body): an
assignment reaches the layers below it, and each run of a repeated body starts from the layer's inputs. On both,
every layer and every run refers to the same memory objects, and the function's caller keeps its own variables.

The builder lowers both as one subroutine per layer. Four things did not cross a layer boundary as solc has them:

- a parameter assigned in a modifier's argument (`m(a = a + 1)`) did not reach the layers below when the
  parameter is ABI-decoded: every layer decoded its own copy of the encoded argument. The entry now decodes once
  and every layer takes the decoded values;
- under legacy such a parameter was not handed to the next run of a repeated body: only parameters detected as
  assigned by the body were. Every layer now hands every parameter back when a modifier can repeat the body;
- a modifier argument that re-points a calldata array or struct parameter changed the variable of the function's
  caller (and, under IR, the next run's): Puya copies a re-assigned mutable argument back into the variable it
  was passed from. Such a parameter is passed between layers as a copy, a memory one is a reference, and the
  function's own frame takes only the results from its layers;
- a write through a `bytes` or `string` memory parameter by one run of a repeated body was not what the next run
  read: the parameter was a value. Under a modifier that can repeat the body, every memory parameter and result
  of the function is a reference, whatever the runs do.

Expected values are solc 0.8.38's on py-evm, per pipeline; 33 of the 47 calls differ between the two. A contract
with `trace` appends a digit per modifier entry: the last expected value is the trace after the call.
"""
from framework.dual import compile_app, dual_call

SAME = object()
TRACED = {"ArgumentWrites", "ArgumentCalldata"}

CASES = (  # fixture, contract, signature, arguments, returned kinds, solc's values under IR, under legacy
    ('modifier_frame_state', 'ArgumentWrites', 'inner(uint256)', [5], ('uint256',),
     [6, 66], [7, 67]),
    ('modifier_frame_state', 'ArgumentWrites', 'innerIncrement(uint256)', [5], ('uint256',),
     [6, 55], [7, 56]),
    ('modifier_frame_state', 'ArgumentWrites', 'innerResult(uint256)', [5], ('uint256',),
     [6, 55], [12, 51]),
    ('modifier_frame_state', 'ArgumentWrites', 'innerRepoint(uint256[],uint256[])', [[1], [2]], ('uint256',),
     [2, 11], [27, 11]),
    ('modifier_frame_state', 'ArgumentWrites', 'innerGrow(uint256[])', [[1]], ('uint256',),
     [2, 22], [3, 23]),
    ('modifier_frame_state', 'ArgumentWrites', 'innerBytes(bytes)', [b'\x04'], ('uint256',),
     [2, 22], [4, 24]),
    ('modifier_frame_state', 'ArgumentWrites', 'innerReadsBodyWrite(uint256)', [5], ('uint256',),
     [5, 55], [57, 57]),
    ('modifier_frame_state', 'ArgumentWrites', 'outer(uint256)', [5], ('uint256',),
     [6, 6], [66, 6]),
    ('modifier_frame_state', 'ArgumentWrites', 'outerNarrow(uint8)', [5], ('uint256',),
     [6, 6], [66, 6]),
    ('modifier_frame_state', 'ArgumentWrites', 'outerSigned(int16)', [-2], ('uint256',),
     [17, 7], [1717, 7]),
    ('modifier_frame_state', 'ArgumentWrites', 'outerFlag(bool)', [False], ('uint256',),
     [1, 1], [11, 1]),
    ('modifier_frame_state', 'ArgumentWrites', 'outerGrow(uint256[])', [[1]], ('uint256',),
     [2, 2], [22, 2]),
    ('modifier_frame_state', 'ArgumentWrites', 'outerBytes(bytes)', [b'\x04'], ('uint256',),
     [2, 2], [22, 2]),
    ('modifier_frame_state', 'ArgumentWrites', 'outerTwo(uint256,uint256)', [1, 2], ('uint256',),
     [23, 23], [2323, 23]),
    ('modifier_frame_state', 'ArgumentWrites', 'once(uint256)', [5], ('uint256',),
     [6, 6], SAME),
    ('modifier_frame_state', 'ArgumentWrites', 'onceTwoModifiers(uint256)', [5], ('uint256',),
     [7, 67], SAME),
    ('modifier_frame_state', 'ArgumentWrites', 'onceResult(uint256)', [5], ('uint256',),
     [6, 5], SAME),
    ('modifier_frame_state', 'SharedWrites', 'member((uint256,uint256))', [[1, 2]], ('uint256',),
     [2], [12]),
    ('modifier_frame_state', 'SharedWrites', 'element(uint256[2])', [[1, 2]], ('uint256',),
     [2], [12]),
    ('modifier_frame_state', 'SharedWrites', 'dynamicElement(uint256[])', [[1, 2]], ('uint256',),
     [2], [12]),
    ('modifier_frame_state', 'SharedWrites', 'nestedElement(uint256[][])', [[[1], [2]]], ('uint256',),
     [2], [12]),
    ('modifier_frame_state', 'SharedWrites', 'byteOf(bytes)', [b'\x04\x05'], ('uint256',),
     [5], [1029]),
    ('modifier_frame_state', 'SharedWrites', 'byteOfString(string)', ['ab'], ('uint256',),
     [98], [24930]),
    ('modifier_frame_state', 'SharedWrites', 'byHelper(bytes)', [b'\x04\x05'], ('uint256',),
     [5], [1029]),
    ('modifier_frame_state', 'SharedWrites', 'thenResult(bytes)', [b'\x04\x05'], ('bytes',),
     [b'\x06\x05'], SAME),
    ('modifier_frame_state', 'SharedWrites', 'internalByte(bytes)', [b'\x04\x05'], ('uint256', 'bytes'),
     [5, b'\x06\x05'], [1029, b'\x06\x05']),
    ('modifier_frame_state', 'SharedWrites', 'innerStops(uint256)', [5], ('uint256',),
     [5], SAME),
    ('modifier_frame_state', 'SharedWrites', 'twiceTwice(uint256)', [1], ('uint256',),
     [1], [1234]),
    ('modifier_frame_state', 'SharedWritesAssembly', 'byteOf(bytes)', [b'\x04\x05'], ('uint256',),
     [5], [1029]),
    ('modifier_frame_state', 'SharedWritesAssembly', 'dynamicElement(uint256[])', [[1, 2]], ('uint256',),
     [2], [12]),
    ('modifier_frame_state', 'SharedWritesAssembly', 'wordInAssembly(uint256[])', [[1, 2]], ('uint256',),
     [2], [12]),
    ('modifier_frame_state', 'SharedWritesAssembly', 'byteInAssembly(bytes)', [b'\x04\x05'], ('uint256',),
     [9], [1033]),
    ('modifier_argument_calldata', 'ArgumentCalldata', 'inner(uint256[])', [[1, 2, 3]], ('uint256',),
     [2, 22], [1, 21]),
    ('modifier_argument_calldata', 'ArgumentCalldata', 'outer(uint256[])', [[1, 2, 3]], ('uint256',),
     [2, 2], [22, 2]),
    ('modifier_argument_calldata', 'ArgumentCalldata', 'calldataCaller(uint256[])', [[1, 2, 3]], ('uint256', 'uint256'),
     [2, 3, 2], SAME),
    ('modifier_argument_calldata', 'ArgumentCalldata', 'calldataLinkCaller(uint256[])', [[1, 2, 3]], ('uint256', 'uint256'),
     [2, 3, 29], SAME),
    ('modifier_argument_calldata', 'ArgumentCalldata', 'publicCaller(uint256[])', [[1, 2, 3]], ('uint256', 'uint256'),
     [2, 3, 2], SAME),
    ('modifier_argument_calldata', 'ArgumentCalldata', 'publicEntry(uint256[])', [[1, 2, 3]], ('uint256',),
     [2, 2], SAME),
    ('modifier_argument_calldata', 'ArgumentCalldata', 'structCaller((uint256,uint256),(uint256,uint256))', [[1, 2], [3, 4]], ('uint256', 'uint256'),
     [3, 1, 3], SAME),
    ('modifier_argument_calldata', 'ArgumentCalldata', 'memoryCaller(uint256[])', [[1, 2, 3]], ('uint256', 'uint256'),
     [4, 3, 4], SAME),
    ('modifier_argument_calldata', 'ArgumentCalldata', 'swapCaller(uint256[],uint256[])', [[1], [2]], ('uint256', 'uint256'),
     [2, 1, 1], SAME),
    ('modifier_argument_calldata', 'ArgumentCalldata', 'bytesCaller(bytes)', [b'\x04\x05'], ('uint256', 'uint256'),
     [4, 2, 4], SAME),
    ('modifier_argument_calldata', 'ArgumentCalldata', 'valueCaller(uint256)', [5], ('uint256', 'uint256'),
     [6, 5, 6], SAME),
    ('modifier_argument_calldata', 'ArgumentCalldata', 'twiceCaller(uint256[])', [[1, 2, 3]], ('uint256', 'uint256'),
     [3, 3, 0], [32, 3, 0]),
    ('modifier_argument_calldata', 'ArgumentCalldata', 'twiceMemoryCaller(uint256[])', [[1, 2, 3]], ('uint256', 'uint256'),
     [3, 3, 0], [31, 3, 0]),
    ('modifier_argument_calldata', 'ArgumentCalldata', 'twiceArgumentCaller(uint256[])', [[1, 2, 3]], ('uint256', 'uint256'),
     [2, 3, 22], [1, 3, 21]),
    ('modifier_argument_calldata', 'ArgumentCalldata', 'writeCaller(uint256[])', [[1, 2]], ('uint256', 'uint256'),
     [2, 3, 0], [12, 3, 0]),
)


def test_layers_share_what_solcs_frame_shares(harness, via_ir, profile, call_values):
    artifacts, apps, wrong = {}, {}, []
    for fixture, contract, sig, args, kinds, ir, legacy in CASES:
        if contract not in apps:
            if fixture not in artifacts:
                artifacts[fixture] = compile_app(harness, fixture, via_ir, profile)
            apps[contract] = harness.deploy(artifacts[fixture], contract)
        app, traced = apps[contract], contract in TRACED
        expected = ir if via_ir or legacy is SAME else legacy
        if traced:
            dual_call(harness, app, profile, "reset()", (), ())
        got = call_values(app, sig, args, kinds)
        if traced:
            got += call_values(app, "trace()", [], ("uint256",))
        if got != expected:
            wrong.append((contract, sig, args, got, expected))
    assert not wrong, wrong
