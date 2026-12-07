"""chd_common's platform-limit predicate is the framework's shared classifier,
loaded without importing the algosdk-backed framework package."""
import subprocess
import sys

import chd_common

ASSERT = ("logic eval error: assert failed pc=88. Details: app=1002, pc=88, "
          r"opcodes=intc_0 // 0\n==\nassert")
BUDGET = ("logic eval error: dynamic cost budget exceeded, executing keccak256: local "
          "program cost was 700. Details: app=1002, pc=1543, opcodes=keccak256")


def test_assert_with_opcodes_suffix_is_a_revert():
    assert not chd_common.is_platform_limit(ASSERT)
    assert not chd_common.is_budget_error(ASSERT)


def test_budget_is_a_platform_limit():
    assert chd_common.is_platform_limit(BUDGET)
    assert chd_common.is_budget_error(BUDGET)


def test_loads_without_framework_package():
    code = ("import sys; sys.modules['algosdk'] = None; import chd_common; "
            "assert 'framework' not in sys.modules; "
            f"assert chd_common.is_platform_limit({BUDGET!r})")
    subprocess.run([sys.executable, "-c", code], cwd=chd_common.HERE, check=True)
