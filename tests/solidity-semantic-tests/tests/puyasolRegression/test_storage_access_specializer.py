"""StorageAccessSpecializer: word accesses whose slot is known go to the page helpers directly.

It only changes cost, so a regression would be silent: pin that the helpers are called where the
slots allow it (a constant declared slot, a mapping entry, an array element at a runtime index).
"""
from framework.compile import awst_roots, compile_sol
from framework.harness import Harness

SOURCE = "puyasolRegression/contracts/storage_fixes.sol"


def _approval(tmp_path, contract):
    artifacts = compile_sol(Harness.resolve_sol_path(SOURCE), tmp_path / "out")
    return artifacts.by_contract[contract]["approval_teal"].read_text()


def test_known_slots_use_the_page_helpers(tmp_path):
    teal = _approval(tmp_path, "ZeroWrites")
    assert "callsub __page_write" in teal      # x (a constant declared slot)
    assert "callsub __far_read" in teal        # m[k] (a hashed slot)
    source = tmp_path / "elements.sol"
    source.write_text("pragma solidity ^0.8.20; contract E { uint[] xs; "
                      "function get(uint i) external view returns (uint) { return xs[i]; } "
                      "function first() external view returns (uint) { return xs[0]; } }")
    calls = _storage_calls(compile_sol(source, tmp_path / "elements"))
    # xs[0]: the data slot folded with its index into one far word; xs[i] (a uint256 index) takes the
    # generic entry, whose body is the far read of the summed slot.
    assert "__far_read" in calls and "__storage_read" in calls, calls


def _storage_calls(artifacts):
    """Storage runtime call targets in the emitted AWST (the helpers' own bodies included)."""
    names = []

    def walk(node):
        if isinstance(node, dict):
            target = node.get("target")
            if node.get("_type") == "SubroutineCallExpression" and isinstance(target, dict):
                name = target.get("target", "")
                if "__storage_" in name or "__page_" in name or "__far_" in name:
                    names.append(name.split("__puyasol_", 1)[-1])
            for value in node.values():
                walk(value)
        elif isinstance(node, list):
            for value in node:
                walk(value)

    walk(awst_roots(artifacts))
    return names


def test_temps_and_shared_slots_keep_their_shape(tmp_path):
    """A hashed slot reaches the page helpers through the temps and SingleEvaluation
    nodes the lowering wraps it in: a storage local bound to a nested member, a
    pinned base, a sub-word write at a mapping member (O4). Only the elements at
    a uint256 index (`f[f.length - 1]`, the push) keep the generic entry."""
    source = tmp_path / "shapes.sol"
    source.write_text("""
pragma solidity ^0.8.20;
contract Shapes {
    struct Pos { uint256 size; uint256[] fills; uint32 lane; uint64 ts; uint256 gap; address who; }
    mapping(address => Pos) positions;
    function last(address who) external view returns (uint256) {
        uint256[] storage f = positions[who].fills;
        return f[f.length - 1];
    }
    function lastInline(address who) external view returns (uint256) {
        return positions[who].fills[positions[who].fills.length - 1];
    }
    function touch(address who, address x) external {
        Pos storage p = positions[who];
        p.lane = 7; p.ts = uint64(block.timestamp); p.who = x;
        positions[who].fills.push(p.size);
    }
}
""")
    calls = _storage_calls(compile_sol(source, tmp_path / "shapes"))
    assert "__far_read" in calls and "__far_write" in calls and "__far_at" in calls, calls
    assert "__page_read" not in calls and "__page_write" not in calls, calls
    generic = [c for c in calls if c in ("__storage_read", "__storage_write")]
    assert len(generic) <= 3, calls
