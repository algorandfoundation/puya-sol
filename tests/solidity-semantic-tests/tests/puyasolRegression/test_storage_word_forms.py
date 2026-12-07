"""Storage words reached in more than one way: a packed field whose assigned value writes its neighbour, one word
through two pointers, through equal indices and in two spellings with calls and copies between the accesses, an
assignment target whose index changes before the store, slots known only at run time in assembly, and parameters
named like the locals the compiler generates.
Expectations: solc 0.8.38 on an EVM."""
import pytest

from framework.dual import compile_app
from framework.evm import evm_call, replay_expectation_lines

INT64 = ("int64",)
NOTHING = ()
UINT256 = ("uint256",)
UINT256_UINT256 = ("uint256", "uint256")
UINT256_UINT256_UINT256 = ("uint256", "uint256", "uint256")

PACKED_FIELDS_WRITTEN_BY_THE_RIGHT_SIDE = (  # signature, arguments, result types, results
    ("f1()", (), UINT256_UINT256, (7, 5)),
    ("f2()", (), UINT256_UINT256, (8, 5)),
    ("f3()", (), UINT256_UINT256_UINT256, (3, 9, 4)),
    ("f4(uint256)", (1,), UINT256_UINT256_UINT256, (3, 9, 4)),
    ("f5()", (), UINT256_UINT256, (6, 8)),
    ("f6()", (), UINT256_UINT256, (7, 5)),
    ("f7()", (), UINT256_UINT256, (7, 11)),
    ("f8()", (), UINT256_UINT256, (4, 3)),
)

STORAGE_WORDS_THROUGH_ALIASES = (  # signature, arguments, result types, results
    ("t1(uint256,uint256)", (1, 1), UINT256_UINT256_UINT256, (1, 2, 3)),
    ("get(uint256)", (1,), ("uint256", "uint256", "uint256", "uint256"), (1, 2, 3, 0)),
    ("t1(uint256,uint256)", (2, 3), UINT256_UINT256_UINT256, (1, 0, 0)),
    ("get(uint256)", (2,), ("uint256", "uint256", "uint256", "uint256"), (1, 0, 3, 0)),
    ("get(uint256)", (3,), ("uint256", "uint256", "uint256", "uint256"), (0, 2, 0, 0)),
    ("t3(uint256,uint256)", (4, 4), UINT256_UINT256, (1, 2)),
    ("t3(uint256,uint256)", (5, 6), UINT256_UINT256, (0, 0)),
    ("get(uint256)", (5,), ("uint256", "uint256", "uint256", "uint256"), (0, 0, 0, 2)),
    ("t5(uint256)", (7,), UINT256_UINT256, (78, 77)),
    ("get(uint256)", (7,), ("uint256", "uint256", "uint256", "uint256"), (0, 0, 0, 77)),
    ("t8(uint256,bool)", (8, True), UINT256_UINT256, (10, 4)),
    ("t8(uint256,bool)", (9, False), UINT256_UINT256, (0, 4)),
    ("get(uint256)", (8,), ("uint256", "uint256", "uint256", "uint256"), (0, 0, 4, 10)),
    ("get(uint256)", (9,), ("uint256", "uint256", "uint256", "uint256"), (0, 0, 4, 5)),
    ("t9(uint256,uint256)", (1, 1), UINT256_UINT256, (20, 1)),
    ("t9(uint256,uint256)", (0, 0), UINT256_UINT256, (21, 21)),
    ("t9(uint256,uint256)", (2, 0), UINT256_UINT256, (10, 21)),
    ("t10(uint256,uint256)", (2, 3), UINT256_UINT256_UINT256, (11, 20, 20)),
    ("t10(uint256,uint256)", (3, 3), UINT256_UINT256_UINT256, (21, 21, 11)),
    ("t10(uint256,uint256)", (0, 5), UINT256_UINT256_UINT256, (11, 20, 0)),
    ("t11(uint256)", (0,), UINT256_UINT256, (8, 8)),
    ("t11(uint256)", (3,), UINT256_UINT256, (6, 3)),
    ("t12()", (), ("uint256", "uint256", "uint256", "uint256"), (3, 0, 4, 1)),
    ("t12()", (), ("uint256", "uint256", "uint256", "uint256"), (3, 0, 5, 2)),
)

STORAGE_WORDS_IN_TWO_SPELLINGS_CALLS = (  # signature, arguments, result types, results
    ("mapAliasWR(uint256,uint256)", (3, 3), UINT256, (2,)),
    ("mapAliasWR(uint256,uint256)", (3, 4), UINT256, (1,)),
    ("mapAliasRWR(uint256,uint256)", (3, 3), UINT256_UINT256, (5, 9)),
    ("mapAliasRWR(uint256,uint256)", (3, 4), UINT256_UINT256, (5, 5)),
    ("mapAliasInc(uint256,uint256)", (3, 3), UINT256, (13,)),
    ("mapAliasInc(uint256,uint256)", (3, 4), UINT256, (10,)),
    ("mapDeadWrite(uint256,uint256)", (3, 3), UINT256_UINT256, (1, 2)),
    ("mapDeadWrite(uint256,uint256)", (5, 6), UINT256_UINT256, (0, 2)),
    ("mapWWW(uint256,uint256)", (3, 3), UINT256_UINT256, (4, 4)),
    ("mapWWW(uint256,uint256)", (3, 4), UINT256_UINT256, (3, 4)),
    ("ptrDeclared(bool)", (True,), UINT256_UINT256, (7, 2)),
    ("ptrDeclared(bool)", (False,), UINT256_UINT256, (1, 2)),
    ("ptrDeclared2(bool)", (True,), UINT256, (4,)),
    ("ptrDeclared2(bool)", (False,), UINT256, (3,)),
    ("ptrDeadWrite(bool)", (True,), UINT256_UINT256, (1, 2)),
    ("ptrDeadWrite(bool)", (False,), UINT256_UINT256, (3, 2)),
    ("ptrDirect()", (), UINT256_UINT256_UINT256, (2, 3, 3)),
    ("ptrMapping(uint256)", (1,), UINT256_UINT256, (2, 5)),
    ("ptrReassign(uint256,uint256)", (1, 2), UINT256_UINT256, (1, 2)),
    ("ptrReassign(uint256,uint256)", (3, 3), UINT256_UINT256, (2, 2)),
    ("ptrTwo(uint256,uint256)", (1, 2), UINT256_UINT256, (1, 1)),
    ("ptrTwo(uint256,uint256)", (3, 3), UINT256_UINT256, (2, 3)),
    ("callBetween()", (), UINT256_UINT256, (1, 2)),
    ("callDead()", (), UINT256, (12,)),
    ("callReadsPending()", (), UINT256, (5,)),
    ("compound()", (), UINT256, (7,)),
    ("inExpr()", (), UINT256, (8,)),
    ("asmAlias(uint256)", (0,), UINT256_UINT256, (2, 32)),
    ("asmAlias(uint256)", (40,), UINT256_UINT256, (1, 22)),
    ("asmAliasDead(uint256)", (0,), UINT256, (1,)),
    ("asmPacked(uint256)", (14,), UINT256_UINT256, (0, 0)),
    ("asmPacked(uint256)", (15,), UINT256_UINT256, (1, 2)),
    ("asmStruct(uint256)", (1,), UINT256_UINT256, (2, 3)),
    ("asmStruct(uint256)", (3,), UINT256_UINT256, (1, 2)),
    ("arrAlias(uint256,uint256)", (3, 2), UINT256, (2,)),
    ("arrAlias(uint256,uint256)", (3, 3), UINT256, (1,)),
    ("arrIdxMove(uint256)", (2,), UINT256_UINT256, (1, 2)),
    ("arrPushPop()", (), UINT256_UINT256_UINT256, (1, 42, 41)),
    ("arrLen()", (), UINT256_UINT256, (1, 0)),
    ("fixedAlias(uint256,uint256)", (1, 1), UINT256_UINT256, (2, 9)),
    ("fixedAlias(uint256,uint256)", (0, 2), UINT256_UINT256, (1, 2)),
    ("fixedCopy()", (), UINT256_UINT256, (5, 6)),
    ("fixedDelete()", (), UINT256_UINT256, (5, 0)),
    ("strKey()", (), UINT256_UINT256, (1, 2)),
    ("strKeyAsm()", (), UINT256_UINT256, (0, 1)),
    ("nested(uint256,uint256)", (2, 2), UINT256, (2,)),
    ("nested(uint256,uint256)", (2, 3), UINT256, (1,)),
    ("viaStored(uint256)", (20,), UINT256, (1,)),
    ("delBetween(uint256)", (9,), UINT256_UINT256, (5, 0)),
    ("swap()", (), UINT256_UINT256, (2, 1)),
    ("structCopy()", (), UINT256_UINT256, (9, 9)),
    ("structMem()", (), UINT256_UINT256, (1, 3)),
    ("evalOrder(uint256)", (30,), UINT256_UINT256_UINT256, (31, 31, 0)),
    ("evalOrder2(uint256)", (2,), UINT256_UINT256_UINT256, (3, 2, 0)),
    ("selfCall()", (), UINT256_UINT256, (1, 9)),
    ("earlyStop(bool)", (False,), UINT256, (78,)),
)

# The calls from the first one that returns no data, as calldata lines: those compare the returned bytes.
STORAGE_WORDS_IN_TWO_SPELLINGS_LINES = (  # signature, calldata, returned (None: reverts)
    ("earlyStop(bool)", (1,), ()),  # the assembly stops: no return data
    ("getX()", (), (77,)),
    ("straightStop()", (), ()),
    ("getX()", (), (55,)),
    ("packed()", (), (3, 5)),
)

STORAGE_TARGET_SLOT_EVALUATED_ONCE_VIA_IR = (  # signature, arguments, result types, results
    ("tupleIdx(uint256)", (0,), UINT256_UINT256_UINT256, (105, 7, 5)),
    ("tupleIdx2(uint256)", (0,), UINT256_UINT256_UINT256, (105, 7, 5)),
    ("tupleMap(uint256)", (40,), UINT256_UINT256, (2, 9)),
    ("compoundIdx(uint256)", (1,), UINT256_UINT256_UINT256, (2, 101, 104)),
    ("compoundIdx2(uint256)", (0,), UINT256_UINT256_UINT256, (3, 101, 105)),
    ("incIdx(uint256)", (2,), UINT256_UINT256_UINT256, (3, 112, 103)),
    ("incIdx2(uint256)", (1,), UINT256_UINT256, (102101, 2101)),  # legacy: (101102, 2101)
    ("mapInc(uint256)", (50,), UINT256_UINT256, (2, 102011)),
    ("postPre(uint256)", (2,), UINT256_UINT256_UINT256, (208, 103, 103)),  # legacy: (208, 102, 104)
    ("nestedAssign(uint256)", (2,), UINT256_UINT256_UINT256, (3, 102, 9)),
    ("structIdx(uint256)", (60,), UINT256_UINT256_UINT256, (5, 6, 6)),
    ("deleteIdx(uint256)", (3,), UINT256_UINT256_UINT256, (4, 0, 104)),
    ("callIdx(uint256)", (4,), UINT256_UINT256, (105, 105)),
    ("condIdx(uint256,bool)", (2, True), UINT256_UINT256, (103, 1)),
    ("condIdx(uint256,bool)", (2, False), UINT256_UINT256, (102, 1)),
    ("loopIdx()", (), UINT256, (728,)),
    ("whileIdx()", (), UINT256, (1528,)),
)

STORAGE_TARGET_SLOT_EVALUATED_ONCE_LEGACY = (  # signature, arguments, result types, results
    ("tupleIdx(uint256)", (0,), UINT256_UINT256_UINT256, (105, 7, 5)),
    ("tupleIdx2(uint256)", (0,), UINT256_UINT256_UINT256, (105, 7, 5)),
    ("tupleMap(uint256)", (40,), UINT256_UINT256, (2, 9)),
    ("compoundIdx(uint256)", (1,), UINT256_UINT256_UINT256, (2, 101, 104)),
    ("compoundIdx2(uint256)", (0,), UINT256_UINT256_UINT256, (3, 101, 105)),
    ("incIdx(uint256)", (2,), UINT256_UINT256_UINT256, (3, 112, 103)),
    ("incIdx2(uint256)", (1,), UINT256_UINT256, (101102, 2101)),  # via-IR: (102101, 2101)
    ("mapInc(uint256)", (50,), UINT256_UINT256, (2, 102011)),
    ("postPre(uint256)", (2,), UINT256_UINT256_UINT256, (208, 102, 104)),  # via-IR: (208, 103, 103)
    ("nestedAssign(uint256)", (2,), UINT256_UINT256_UINT256, (3, 102, 9)),
    ("structIdx(uint256)", (60,), UINT256_UINT256_UINT256, (5, 6, 6)),
    ("deleteIdx(uint256)", (3,), UINT256_UINT256_UINT256, (4, 0, 104)),
    ("callIdx(uint256)", (4,), UINT256_UINT256, (105, 105)),
    ("condIdx(uint256,bool)", (2, True), UINT256_UINT256, (103, 1)),
    ("condIdx(uint256,bool)", (2, False), UINT256_UINT256, (102, 1)),
    ("loopIdx()", (), UINT256, (728,)),
    ("whileIdx()", (), UINT256, (1528,)),
)

YUL_STORAGE_SLOTS_AT_RUN_TIME = (  # signature, arguments, result types, results
    ("yulAlias(uint256,uint256)", (50, 50), UINT256, (2,)),
    ("yulAlias(uint256,uint256)", (50, 51), UINT256, (1,)),
    ("yulAlias(uint256,uint256)", (0, 0), UINT256, (2,)),
    ("yulAddAlias(uint256)", (60,), UINT256, (2,)),
    ("yulSumAlias(uint256,uint256)", (70, 1), UINT256, (2,)),
    ("yulSumAlias(uint256,uint256)", (70, 2), UINT256, (1,)),
    ("yulReassign(uint256)", (80,), UINT256, (21,)),
    ("yulIndirect()", (), UINT256, (65,)),
    ("yulMem(uint256,uint256)", (1, 2), UINT256, (2211,)),
    ("yulMem(uint256,uint256)", (3, 3), UINT256, (2222,)),
    ("yulMemLoad(uint256,uint256)", (90, 91), UINT256, (2211,)),
    ("yulMemLoad(uint256,uint256)", (92, 92), UINT256, (2222,)),
    ("mixMap(uint256)", (5,), UINT256_UINT256, (4, 6)),
    ("mixArr(uint256)", (2,), UINT256_UINT256, (3, 8)),
    ("mixDeclared(uint256)", (1,), UINT256_UINT256, (94, 6)),
    ("mixDeclared(uint256)", (0,), UINT256_UINT256, (67, 4)),
    ("transientSlot()", (), UINT256, (21,)),
    ("cond(bool)", (True,), UINT256, (31,)),
    ("cond(bool)", (False,), UINT256, (22,)),
    ("shortCircuit(bool)", (True,), UINT256, (109,)),
    ("shortCircuit(bool)", (False,), UINT256, (1,)),
    ("condCall(bool)", (True,), UINT256, (19,)),
    ("condCall(bool)", (False,), UINT256, (3,)),
    ("loop(uint256)", (5,), UINT256, (31,)),
    ("countdown()", (), UINT256, (3,)),
    ("leave_(uint256)", (100,), UINT256, (42,)),
    ("wrap()", (), UINT256_UINT256, (7, 2)),
)

PARAMETERS_NAMED_LIKE_ARITHMETIC_LOCALS = (  # signature, arguments, result types, results
    ("f(int64,int64)", (100, 7), INT64, (102,)),
    ("g(int64,int64)", (100, 8), INT64, (104,)),
    ("h(int64,int64)", (100, 7), INT64, (102,)),
)

PARAMETERS_NAMED_LIKE_COPY_LOCALS = (  # signature, arguments, result types, results
    ("setB(uint256,uint256)", (0, 11), NOTHING, ()),
    ("setB(uint256,uint256)", (199, 22), NOTHING, ()),
    ("copy(uint64,uint64)", (7, 9), ("uint64", "uint64"), (7, 9)),
    ("getA(uint256)", (0,), UINT256, (11,)),
    ("getA(uint256)", (199,), UINT256, (22,)),
)


RUNS = (  # fixture, contract, via-IR, fee, budget pool, calls, calldata lines
    pytest.param("evm/packed_fields_written_by_the_right_side", "PackedFieldsWrittenByTheRightSide", False, 40_000, 8,
     PACKED_FIELDS_WRITTEN_BY_THE_RIGHT_SIDE, (), id="packed_fields_written_by_the_right_side-evm-legacy"),
    pytest.param("evm/storage_words_through_aliases", "StorageWordsThroughAliases", True, 40_000, 10,
     STORAGE_WORDS_THROUGH_ALIASES, (), id="storage_words_through_aliases-evm-via-ir"),
    pytest.param("evm/storage_words_in_two_spellings", "StorageWordsInTwoSpellings", True, 40_000, 8,
     STORAGE_WORDS_IN_TWO_SPELLINGS_CALLS, STORAGE_WORDS_IN_TWO_SPELLINGS_LINES,
     id="storage_words_in_two_spellings-evm-via-ir"),
    pytest.param("evm/storage_words_in_two_spellings", "StorageWordsInTwoSpellings", False, 40_000, 8,
     STORAGE_WORDS_IN_TWO_SPELLINGS_CALLS, STORAGE_WORDS_IN_TWO_SPELLINGS_LINES,
     id="storage_words_in_two_spellings-evm-legacy"),
    pytest.param("evm/storage_target_slot_evaluated_once", "StorageTargetSlotEvaluatedOnce", True, 80_000, 12,
     STORAGE_TARGET_SLOT_EVALUATED_ONCE_VIA_IR, (), id="storage_target_slot_evaluated_once-evm-via-ir"),
    pytest.param("evm/storage_target_slot_evaluated_once", "StorageTargetSlotEvaluatedOnce", False, 80_000, 12,
     STORAGE_TARGET_SLOT_EVALUATED_ONCE_LEGACY, (), id="storage_target_slot_evaluated_once-evm-legacy"),
    pytest.param("evm/yul_storage_slots_at_run_time", "YulStorageSlotsAtRunTime", True, 40_000, 8,
     YUL_STORAGE_SLOTS_AT_RUN_TIME, (), id="yul_storage_slots_at_run_time-evm-via-ir"),
    pytest.param("evm/yul_storage_slots_at_run_time", "YulStorageSlotsAtRunTime", False, 40_000, 8,
     YUL_STORAGE_SLOTS_AT_RUN_TIME, (), id="yul_storage_slots_at_run_time-evm-legacy"),
    pytest.param("evm/parameters_named_like_arithmetic_locals", "ParametersNamedLikeArithmeticLocals", True, 40_000, 8,
     PARAMETERS_NAMED_LIKE_ARITHMETIC_LOCALS, (), id="parameters_named_like_arithmetic_locals-evm-via-ir"),
    pytest.param("evm/parameters_named_like_copy_locals", "ParametersNamedLikeCopyLocals", True, 80_000, 12,
     PARAMETERS_NAMED_LIKE_COPY_LOCALS, (), id="parameters_named_like_copy_locals-evm-via-ir"),
)


@pytest.mark.parametrize("fixture, contract, via_ir, extra_fee, budget_pool, cases, lines", RUNS)
def test_storage_word_forms(harness, fixture, contract, via_ir, extra_fee, budget_pool, cases, lines):
    app = harness.deploy(compile_app(harness, fixture, via_ir, "evm"), contract)
    wrong = []
    for sig, args, kinds, values in cases:
        try:
            got = evm_call(harness, app, sig, args, kinds, extra_fee=extra_fee, budget_pool=budget_pool)
        except Exception as error:  # the harness raises on another outcome than the row's
            got = f"{type(error).__name__}: {error}"[:300]
        if got != values:
            wrong.append((sig, args, got, values))
    assert not wrong, (len(wrong), wrong[:20])
    replay_expectation_lines(harness, app, lines, extra_fee=extra_fee, budget_pool=budget_pool)
