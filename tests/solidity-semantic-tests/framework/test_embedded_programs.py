"""The TEAL programs the compiler embeds as bytes are their tracked sources, assembled by the pinned Puya."""

import re
import subprocess

from .paths import PUYA, PUYA_SOL_ROOT

CALLS = PUYA_SOL_ROOT / "src" / "builder" / "ast" / "calls"

# Prints the bytecode of each TEAL file it is given, assembled with the pinned Puya's encoder. The sources spell out
# their constant blocks and labels, so every line is one AVM op.
ASSEMBLE = r'''
import sys
from puya.ussemble import assemble, models
from puya.ussemble.op_spec import OP_SPECS
from puya.ussemble.op_spec_models import ImmediateEnum, ImmediateKind

for path in sys.argv[1:]:
    version, ops, labels = None, [], {}
    for line in open(path).read().splitlines():
        words = line.split("//")[0].split()
        if not words:
            continue
        if words[0] == "#pragma":
            version = int(words[2])
            continue
        if words[0].endswith(":"):
            labels[words[0][:-1]] = len(ops)
            continue
        name, rest, immediates = words[0], words[1:], []
        for kind in OP_SPECS[name].immediates:
            if kind == ImmediateKind.varuint_array:
                immediates.append([int(word) for word in rest])
                rest = []
            elif kind == ImmediateKind.label:
                immediates.append(models.Label(rest.pop(0)))
            elif kind in (ImmediateKind.uint8, ImmediateKind.varuint):
                immediates.append(int(rest.pop(0)))
            elif isinstance(kind, ImmediateEnum):
                immediates.append(rest.pop(0))
            else:
                sys.exit(f"{path}: {name}: immediate {kind} not supported")
        if rest:
            sys.exit(f"{path}: {name}: unexpected immediates {rest}")
        ops.append(models.AVMOp(source_location=None, op_code=name, immediates=immediates))
    varint = version >= assemble._AVM_VARINT_BRANCH_VERSION
    start = assemble._encode_varuint(version)
    pcs, offsets = assemble._compute_pcs(ops, labels, start_pc=len(start), varint_branches=varint)
    code = start + b"".join(assemble._encode_op(op, varint_label_immediates=varint,
        get_label_offset=lambda label, i=i: offsets.get(i, pcs[labels[label.name]] - pcs[i + 1]))
        for i, op in enumerate(ops))
    print(code.hex())
'''


def embedded(name):
    """The hex literal `name` in SolNewExpression.cpp."""
    source = (CALLS / "SolNewExpression.cpp").read_text()
    match = re.search(name + r'\s*=\s*"([0-9a-f]+)";', source)
    assert match, f"{name} not found"
    return match.group(1)


def test_ghost_creator_helper_is_its_source():
    sources = [CALLS / "GhostCreatorHelper.approval.teal", CALLS / "GhostCreatorHelper.clear.teal"]
    result = subprocess.run([str(PUYA.parent / "python"), "-I", "-c", ASSEMBLE, *map(str, sources)],
                            capture_output=True, text=True, timeout=60)
    assert result.returncode == 0, result.stderr
    assert result.stdout.split() == [embedded("ghostHelperProgram"), embedded("ghostHelperClear")]
