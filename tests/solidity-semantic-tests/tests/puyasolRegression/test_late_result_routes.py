"""The routes by which a modifier's code after the body reaches the object a function returns.

solc binds a memory result to the returned reference and reads it when the function exits. The builder holds an
unnamed result of a function only reached externally as the ABI copy, taken at the return statement, unless a
modifier runs code after its placeholder and something can write the returned object: then the result is one
more name of that object and is read at the exit. "Something can write it": a declaration the object is handed
over from or to (an argument and its parameter, a returned local, a bound call result) is written through, or
has a second name (bound to another variable, stored into another object, kept by a struct). Assembly is not a
case of that rule: a function in the call context of a block that names a memory object or observes the layout
holds all of its parameters, results and locals in memory, the result included.

Every route has to end in one of those, or the copy is taken too early. The calls:

- the returned object reached through the modifier's argument: directly, through a local, an internal call, a
  conditional, a struct member, an array element, a struct or array that holds it (built by a constructor, by a
  member or element assignment, by an inline array), a helper that writes, a local or a struct inside the
  modifier, an argument that is itself a call, a conditional, a constructor or an element;
- nothing writes the returned object after the body (a lock, a modifier that only reads, a write to another
  object, a write by the body itself): the value is what the body returned;
- the same function shape as an internal function, named results, and the same aliases without a modifier;
- with assembly in the program: a write through a named reference, an address that one modifier stores and
  another writes to.

With the copy always taken at the return statement, 30 of the 56 calls of the first contract differ from solc.
Expected values are solc 0.8.38's on py-evm, the same on both pipelines.
"""
from framework.dual import compile_app

CASES = (  # contract, signature, arguments, returned kinds, solc's values
    # LateResultRoutes: the modifier writes what is returned.
    ('LateResultRoutes', 'uDirect((uint256,uint256))', [[1, 2]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'uLocal((uint256,uint256))', [[1, 2]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'uCall((uint256,uint256))', [[1, 2]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'uTernary((uint256,uint256))', [[1, 2]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'uWrap((uint256,uint256))', [[1, 2]], ('((uint256,uint256),uint256[])',),
     [[[11, 2], [0]]]),
    ('LateResultRoutes', 'uWrapMember((uint256,uint256))', [[1, 2]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'uStored((uint256,uint256))', [[1, 2]], ('(uint256,uint256)[]',),
     [[[11, 2]]]),
    ('LateResultRoutes', 'uElementOf((uint256,uint256))', [[1, 2]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'uFieldAssign((uint256,uint256))', [[1, 2]], ('((uint256,uint256),uint256[])',),
     [[[11, 2], [0]]]),
    ('LateResultRoutes', 'uHelper((uint256,uint256))', [[1, 2]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'uLockBump((uint256,uint256))', [[1, 2]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'uInlineArray((uint256,uint256))', [[1, 2]], ('(uint256,uint256)[2]',),
     [[[11, 2], [11, 2]]]),
    ('LateResultRoutes', 'uInlineLocal((uint256,uint256))', [[1, 2]], ('(uint256,uint256)[2]',),
     [[[11, 2], [5, 6]]]),
    ('LateResultRoutes', 'uHold((uint256,uint256))', [[1, 2]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'uArgCall((uint256,uint256))', [[1, 2]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'uViaLocal((uint256,uint256))', [[1, 2]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'uViaHolder((uint256,uint256))', [[1, 2]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'uMember(((uint256,uint256),uint256[]))', [[[1, 2], [3, 4]]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'uMemberList(((uint256,uint256),uint256[]))', [[[1, 2], [3, 4]]], ('uint256[]',),
     [[13, 4]]),
    ('LateResultRoutes', 'uMemberCall(((uint256,uint256),uint256[]))', [[[1, 2], [3, 4]]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'uHolder(((uint256,uint256),uint256[]))', [[[1, 2], [3, 4]]], ('((uint256,uint256),uint256[])',),
     [[[11, 2], [3, 4]]]),
    ('LateResultRoutes', 'uInnerBoth(((uint256,uint256),uint256[]))', [[[1, 2], [3, 4]]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'uElement((uint256,uint256)[])', [[[1, 2], [3, 4]]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'uArgElement((uint256,uint256)[])', [[[1, 2], [3, 4]]], ('(uint256,uint256)[]',),
     [[[11, 2], [3, 4]]]),
    ('LateResultRoutes', 'uTuple((uint256,uint256),uint256[])', [[1, 2], [5, 6]], ('(uint256,uint256)', 'uint256[]'),
     [[11, 2], [15, 6]]),
    ('LateResultRoutes', 'uFixed(uint256[2])', [[1, 2]], ('uint256[2]',),
     [[11, 2]]),
    ('LateResultRoutes', 'uList(uint256[])', [[1, 2, 3]], ('uint256[]',),
     [[11, 2, 3]]),
    ('LateResultRoutes', 'uBytes(bytes)', [b'AB'], ('bytes',),
     [b'zB']),
    ('LateResultRoutes', 'uPick((uint256,uint256),(uint256,uint256))', [[1, 2], [3, 4]], ('(uint256,uint256)',),
     [[13, 4]]),
    ('LateResultRoutes', 'uArgTernary((uint256,uint256),(uint256,uint256))', [[1, 2], [3, 4]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'uArgWrap((uint256,uint256),uint256[])', [[1, 2], [5, 6]], ('(uint256,uint256)',),
     [[11, 2]]),
    # LateResultRoutes: nothing writes it after the body.
    ('LateResultRoutes', 'uPeek((uint256,uint256))', [[1, 2]], ('(uint256,uint256)',),
     [[1, 2]]),
    ('LateResultRoutes', 'uOther((uint256,uint256),(uint256,uint256))', [[1, 2], [3, 4]], ('(uint256,uint256)',),
     [[1, 2]]),
    ('LateResultRoutes', 'uLock()', [], ('(uint256,uint256)',),
     [[1, 2]]),
    ('LateResultRoutes', 'uLockParam((uint256,uint256))', [[1, 2]], ('(uint256,uint256)',),
     [[1, 2]]),
    ('LateResultRoutes', 'uLockBig(uint256)', [7], ('((uint256,uint256),uint256[])',),
     [[[7, 8], [0, 0]]]),
    ('LateResultRoutes', 'uLockBodyWrite((uint256,uint256))', [[1, 2]], ('(uint256,uint256)',),
     [[6, 2]]),
    ('LateResultRoutes', 'uLockNew(uint256)', [7], ('uint256[]',),
     [[7, 0]]),
    ('LateResultRoutes', 'uLockBytes(bytes)', [b'AB'], ('bytes',),
     [b'ABAB']),
    # LateResultRoutes: an internal function under the modifier.
    ('LateResultRoutes', 'uInternal((uint256,uint256))', [[1, 2]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'uInternalMember(((uint256,uint256),uint256[]))', [[[1, 2], [3, 4]]], ('(uint256,uint256)',),
     [[11, 2]]),
    # LateResultRoutes: named results.
    ('LateResultRoutes', 'nDirect((uint256,uint256))', [[1, 2]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'nCall((uint256,uint256))', [[1, 2]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'nWrap((uint256,uint256))', [[1, 2]], ('((uint256,uint256),uint256[])',),
     [[[11, 2], [0]]]),
    ('LateResultRoutes', 'nStored((uint256,uint256))', [[1, 2]], ('(uint256,uint256)[]',),
     [[[11, 2]]]),
    ('LateResultRoutes', 'nFieldAssign((uint256,uint256))', [[1, 2]], ('((uint256,uint256),uint256[])',),
     [[[11, 2], [0]]]),
    ('LateResultRoutes', 'nMember(((uint256,uint256),uint256[]))', [[[1, 2], [3, 4]]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'nMemberList(((uint256,uint256),uint256[]))', [[[1, 2], [3, 4]]], ('uint256[]',),
     [[13, 4]]),
    ('LateResultRoutes', 'nInnerBoth(((uint256,uint256),uint256[]))', [[[1, 2], [3, 4]]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'nElement((uint256,uint256)[])', [[[1, 2], [3, 4]]], ('(uint256,uint256)',),
     [[11, 2]]),
    # LateResultRoutes: the same aliases without a modifier.
    ('LateResultRoutes', 'gMember(((uint256,uint256),uint256[]))', [[[1, 2], [3, 4]]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'gMemberLocal(((uint256,uint256),uint256[]))', [[[1, 2], [3, 4]]], ('uint256', '(uint256,uint256)'),
     [11, [11, 2]]),
    ('LateResultRoutes', 'gElement((uint256,uint256)[])', [[[1, 2], [3, 4]]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutes', 'gWrap((uint256,uint256))', [[1, 2]], ('((uint256,uint256),uint256[])',),
     [[[11, 2], [0]]]),
    ('LateResultRoutes', 'gStored((uint256,uint256))', [[1, 2]], ('(uint256,uint256)[]',),
     [[[11, 2]]]),
    ('LateResultRoutes', 'gFieldAssign((uint256,uint256))', [[1, 2]], ('((uint256,uint256),uint256[])',),
     [[[11, 2], [0]]]),
    # LateResultRoutesAssembly: with assembly in the program.
    ('LateResultRoutesAssembly', 'uAsm((uint256,uint256))', [[1, 2]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutesAssembly', 'uStash((uint256,uint256))', [[1, 2]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutesAssembly', 'uDirect((uint256,uint256))', [[1, 2]], ('(uint256,uint256)',),
     [[11, 2]]),
    ('LateResultRoutesAssembly', 'uLockParam((uint256,uint256))', [[1, 2]], ('(uint256,uint256)',),
     [[1, 2]]),
    ('LateResultRoutesAssembly', 'uLockBig(uint256)', [7], ('((uint256,uint256),uint256[])',),
     [[[7, 8], [0, 0]]]),
)


def test_a_late_write_reaches_the_result_by_every_route(harness, via_ir, profile, call_values):
    artifact, apps, wrong = compile_app(harness, "late_result_routes", via_ir, profile), {}, []
    for contract, sig, args, kinds, expected in CASES:
        if contract not in apps:
            apps[contract] = harness.deploy(artifact, contract)
        got = call_values(apps[contract], sig, args, kinds)
        if got != expected:
            wrong.append((contract, sig, args, got, expected))
    assert not wrong, wrong
