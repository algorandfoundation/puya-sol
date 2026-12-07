"""Loops whose condition reads storage that the body, a call, assembly or a storage reference changes.

Every round of a condition must see what the round before it stored: a word read once and kept, or a write carried
past the loop's head, would end the loop early or never. The forms: `while`, `for` and `do`; the word read before
the loop, in its condition, in its body and after it; the same word twice in one condition; two fields of one word;
an array's length with `push` and `pop` in the body; a mapping's word, struct members and a fixed array's; nested
loops; `break` and `continue`; a call, an assignment and an increment inside the condition; a conditional and a
short-circuit condition; assembly's `sload` and `sstore` on the same word; a write through a storage reference.
Results are solc 0.8.38's on py-evm, the same under both of its code generators.
"""
import pytest

from framework.dual import compile_app, invoke

BOUNDS = (0, 1, 4, 9)
LOOPS = (  # function, then its result for each bound
    ("whileCounter", 0, 1001, 4004, 9009),
    ("readAround", 303, 303, 3305, 15309),
    ("forCounter", 1, 1, 3004, 15016),
    ("doWhile", 1003, 1003, 2006, 3009),
    ("twiceInCondition", 0, 1001, 4004, 8008),
    ("packedFields", 0, 20201, 200804, 901809),
    ("packedBoth", 0, 10003, 20203, 40406),
    ("pushUntil", 0, 1, 1204, 7209),
    ("popWhile", 0, 1, 702, 4202),
    ("mappingCondition", 0, 10002, 20006, 50030),
    ("structCondition", 0, 10102, 20204, 30306),
    ("nested", 0, 101, 1004, 4509),
    ("nestedStorage", 0, 101, 1004, 4509),
    ("breakContinue", 0, 101, 404, 1609),
    ("callInCondition", 1, 1, 604, 3609),
    ("viewInCondition", 0, 102, 204, 510),
    ("shortCircuit", 202, 202, 502, 1002),
    ("ternaryCondition", 0, 101, 303, 909),
    ("assemblyWord", 0, 101, 404, 909),
    ("assemblyCondition", 0, 102, 204, 510),
    ("throughReference", 0, 102, 204, 510),
    ("writtenByCall", 0, 101, 404, 909),
    ("assignInCondition", 0, 103, 206, 309),
    ("incrementInCondition", 1, 102, 1005, 4510),
    ("preIncrementInCondition", 1, 1, 604, 3609),
)


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_storage_reads_in_loop_conditions(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "storage_reads_in_loop_conditions", via_ir, profile),
                         "StorageReadsInLoopConditions")
    wrong = []
    for function, *results in LOOPS:
        for bound, expected in zip(BOUNDS, results, strict=True):
            got = invoke(harness, app, profile, function + "(uint256)", [bound])
            if got != (expected,):
                wrong.append((function, bound, got, expected))
    assert not wrong, (len(wrong), wrong[:20])
