"""Pure-guard modifiers (checks then a final `_`) run as one shared subroutine
per definition instead of being re-translated into every function; impure
shapes (code after `_`, `_` inside a branch, two placeholders), single uses
and bodies reaching a Yul calldata consumer keep the chain.
Every test deploys its own instance; counters are asserted as deltas."""
import re

import pytest

from framework import as_int
from framework.revert import Check

SOURCE = "puyasolRegression/contracts/modifier_guard_sharing.sol"


@pytest.fixture
def artifacts(harness):
    return harness.compile(SOURCE)


def fresh(harness, artifacts):
    return harness.deploy(artifacts, "GuardOverride")


def calls(harness, app):
    return as_int(harness.call(app, "calls()").abi_return)


def test_guards_with_arguments_and_chains(harness, artifacts):
    app = fresh(harness, artifacts)
    before = calls(harness, app)
    assert as_int(harness.call(app, "a(uint256)", 4).abi_return) == 5
    assert calls(harness, app) == before + 1
    assert harness.call(app, "a(uint256)", 0, expect_revert=Check('Zero')).reverted
    assert as_int(harness.call(app, "b(uint256,uint256)", 3, 2).abi_return) == 6
    assert harness.call(app, "b(uint256,uint256)", 0, 0, expect_revert=Check('Zero')).reverted
    assert harness.call(app, "b(uint256,uint256)", 11, 2, expect_revert=Check('Capped')).reverted
    assert as_int(harness.call(app, "c(uint256)", 5).abi_return) == 105
    assert harness.call(app, "c(uint256)", 0, expect_revert=Check('Zero')).reverted
    assert as_int(harness.call(app, "d(uint256)", 7).abi_return) == 107
    assert as_int(harness.call(app, "entered()").abi_return) == 0


def test_impure_shapes_keep_the_chain(harness, artifacts):
    app = fresh(harness, artifacts)
    before = calls(harness, app)
    assert as_int(harness.call(app, "e()").abi_return) == before + 1
    assert as_int(harness.call(app, "f()").abi_return) == before + 3
    assert calls(harness, app) == before + 3


def test_memory_payable_and_override(harness, artifacts):
    app = fresh(harness, artifacts)
    assert as_int(harness.call(app, "g(uint256[])", [9, 8]).abi_return) == 9
    assert harness.call(app, "g(uint256[])", [], expect_revert=Check('Zero')).reverted
    assert as_int(harness.call(app, "k(uint256)", 2).abi_return) == 6
    harness.call(app, "setStrict(bool)", False)
    assert harness.call(app, "k(uint256)", 2, expect_revert=Check('Inactive')).reverted
    harness.call(app, "setActive(bool)", False)
    assert as_int(harness.call(app, "e()").abi_return) == 0
    assert calls(harness, app) == 99
    assert as_int(harness.call(app, "a(uint256)", 4).abi_return) == 5


def guard_names(artifacts, contract):
    teal = artifacts.by_contract[contract]["approval_teal"].read_text()
    labels = re.findall(r"^(__guard_\w+):$", teal, re.M)
    names = {re.sub(r"_\d+$", "", label) for label in labels}
    assert len(labels) == len(names)
    return teal, names


@pytest.mark.one_program("reads the guards in the one program")
def test_one_subroutine_per_guard_definition(artifacts):
    teal, names = guard_names(artifacts, "GuardOverride")
    assert names == {"__guard_onlyOwner", "__guard_notZero", "__guard_whenActive"}
    assert teal.count("callsub __guard_onlyOwner") >= 3
    assert "__guard_capped" not in teal


def test_calldata_consumers_keep_the_chain(harness, artifacts):
    app = harness.deploy(artifacts, "GuardCalldata")
    assert as_int(harness.call(app, "p(uint256)", 1).abi_return) == 2
    assert as_int(harness.call(app, "q(uint256)", 1).abi_return) == 3
    assert calls(harness, app) == 3
    _, names = guard_names(artifacts, "GuardCalldata")
    assert names == set()


def test_message_guards_share(harness, artifacts):
    app = harness.deploy(artifacts, "GuardMessage")
    assert as_int(harness.call(app, "p(uint256)", 1).abi_return) == 2
    assert as_int(harness.call(app, "q(uint256)", 1).abi_return) == 3
    assert calls(harness, app) == 3
    _, names = guard_names(artifacts, "GuardMessage")
    assert names == {"__guard_sigKnown", "__guard_hasSelector"}
