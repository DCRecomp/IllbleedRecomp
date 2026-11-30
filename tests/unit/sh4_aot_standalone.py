import subprocess
import sys


def execute(executable):
    return subprocess.run([executable], capture_output=True, text=True, timeout=5, check=False)


(program, unmapped_program, readonly_program, trap_program, seeded_program, table_program,
 relative_table_program, register_load_program, bounded_table_program) = sys.argv[1:]

# Save/restore PR on the stack, call a subroutine with a PC-relative literal
# and return through the host sentinel after the last delay slot.
result = execute(program)
assert result.returncode == 0, result
assert result.stdout == "R0=42\n", result
assert not result.stderr, result

# The targets are read from the guest image at runtime, without static
# constant folding. Both are supplied to the translator explicitly.
result = execute(seeded_program)
assert result.returncode == 0, result
assert result.stdout == "R0=12\n", result
assert not result.stderr, result

# The index is read from memory. This selects the second contiguous pointer.
result = execute(table_program)
assert result.returncode == 0, result
assert result.stdout == "R0=43\n", result
assert not result.stderr, result

# The second signed offset is negative and lands before the table.
result = execute(relative_table_program)
assert result.returncode == 0, result
assert result.stdout == "R0=43\n", result
assert not result.stderr, result

# A post-incremented pointer selects the second destination of two.
result = execute(register_load_program)
assert result.returncode == 0, result
assert result.stdout == "R0=42\n", result
assert not result.stderr, result

# The index comes from scratch RAM and the AND instruction bounds it.
result = execute(bounded_table_program)
assert result.returncode == 0, result.stderr
assert result.stdout == "R0=42\n", result
assert not result.stderr, result

for executable, diagnostic in (
    (unmapped_program, "SH-4: no translated code at 0x0\n"),
    (readonly_program, "SH-4: write to read-only image at 0x1020\n"),
    (trap_program, "SH-4: TRAPA 0x1 requires an exception handler\n"),
):
    result = execute(executable)
    assert result.returncode == 1, result
    assert result.stderr == diagnostic, result
    assert not result.stdout, result
