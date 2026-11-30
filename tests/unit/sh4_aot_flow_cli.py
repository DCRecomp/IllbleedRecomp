from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory


tool, fixture, indirect_fixture = map(Path, sys.argv[1:])
words = fixture.read_text(encoding="ascii").split()
image = b"".join(int(word, 16).to_bytes(2, "little") for word in words)


def run(*args):
    return subprocess.run([tool, *args], capture_output=True, check=False, timeout=10)


with TemporaryDirectory(dir=Path.cwd()) as work:
    root = Path(work)
    binary = root / "synthetic.bin"
    output = root / "translated.cpp"
    options = ("--base", "1000", "--entry", "1004")
    binary.write_bytes(image)
    from_words = run(*options, *words)
    assert from_words.returncode == 0, from_words.stderr
    from_file = run(*options, "--input", binary)
    assert from_file.returncode == 0, from_file.stderr
    assert from_file.stdout == from_words.stdout
    assert b"instruction_6:" not in from_file.stdout
    assert b"instruction_16:" in from_file.stdout
    assert b"goto dispatch_entry;" in from_file.stdout
    standalone_file = run(*options, "--standalone", "--input", binary)
    standalone_words = run(*options, "--standalone", *words)
    assert standalone_file.returncode == 0, standalone_file.stderr
    assert standalone_words.returncode == 0, standalone_words.stderr
    assert standalone_file.stdout == standalone_words.stdout
    assert b"int main()" in standalone_file.stdout
    assert b"int main()" not in from_file.stdout
    bad_destination = run("--output", root, *options, "--standalone", "--input", binary)
    assert bad_destination.returncode == 1, bad_destination
    assert b"cannot write" in bad_destination.stderr
    if Path("/dev/full").is_char_device():
        disk_full = run("--output", "/dev/full", "--entry", "0", "--standalone", "0009")
        assert disk_full.returncode == 1, disk_full
        assert b"cannot write" in disk_full.stderr
    assert run("--base", "1000", *words).returncode != 0
    same_file = run(*options, "--input", binary, "--output", binary)
    assert same_file.returncode == 1, same_file
    assert b"input and output refer to the same file" in same_file.stderr
    assert binary.read_bytes() == image

    def reject(message, *args):
        result = run("--output", output, *args)
        assert result.returncode == 1, result
        assert message in result.stderr, result.stderr
        assert not output.exists()

    reject(b"entry address outside input", "--base", "1000", "--entry", "FFFF0000", "--input", binary)
    reject(b"invalid entry address", "--base", "1000", "--entry", "1001", "--input", binary)
    reject(b"cannot combine", *options, "--input", binary, "0009")
    reject(b"input address range wraps", "--base", "FFFFFFFE", "--input", binary)
    reject(b"illegal instruction at instruction 0", "--entry", "0", "FFFF")
    reject(b"illegal instruction at instruction 2", "--entry", "0", "B000", "0009", "FFFF")
    reject(b"missing delay slot", "--entry", "0", "000B")
    reject(b"illegal in a delay slot", "--entry", "0", "A000", "C700", "0009")
    reject(b"branch target outside input", "--entry", "0", "A001", "0009", "0009")
    reject(b"--standalone requires --entry", "--standalone", "0009")
    reject(b"standalone memory range wraps",
           "--standalone", "--base", "FFFEFFFE", "--entry", "FFFEFFFE", "0009")
    binary.write_bytes(b"\x09")
    reject(b"whole 16-bit words", "--input", binary)

    successful_write = run("--output", output, *options, *words)
    assert successful_write.returncode == 0, successful_write.stderr
    successful_source = output.read_bytes()
    assert successful_source.splitlines() == from_words.stdout.splitlines()
    failed_overwrite = run("--output", output, "--entry", "0", "FFFF")
    assert failed_overwrite.returncode == 1, failed_overwrite
    assert output.read_bytes() == successful_source
    report_to_file = run("--output", output, "--report-flow", "--entry", "0", "0009")
    assert report_to_file.returncode == 0, report_to_file.stderr
    assert report_to_file.stderr.splitlines() == [b"flow indirect=0"]
    assert not report_to_file.stdout
    assert b"flow indirect" not in output.read_bytes()
    failed_report = run("--output", output, "--report-flow", "--entry", "0", "FFFF")
    assert failed_report.returncode == 1, failed_report
    assert b"flow indirect" not in failed_report.stderr

    # The final four bytes hold an address whose high half must be preserved.
    high_base_words = ("000B", "0009", "000B", "0009", "0004", "1234")
    binary.write_bytes(b"".join(int(word, 16).to_bytes(2, "little") for word in high_base_words))
    high_base = run("--base", "12340000", "--entry", "12340000",
                    "--indirect-table", "12340008:1", "--input", binary)
    assert high_base.returncode == 0, high_base.stderr
    assert b"instruction_2:" in high_base.stdout
    assert b"instruction_4:" not in high_base.stdout

indirect_words = indirect_fixture.read_text(encoding="ascii").split()
indirect_options = ("--base", "1000", "--entry", "1000")
seeded = run(*indirect_options, "--indirect-target", "1018", "--indirect-target", "1028", *indirect_words)
assert seeded.returncode == 0, seeded.stderr
assert b"instruction_12:" in seeded.stdout
assert b"instruction_20:" in seeded.stdout
assert b"instruction_18:" not in seeded.stdout
duplicate = run(*indirect_options, "--indirect-target", "1000", "--indirect-target", "1018",
                "--indirect-target", "1018", "--indirect-target", "1028", *indirect_words)
assert duplicate.returncode == 0, duplicate.stderr
assert duplicate.stdout == seeded.stdout

from_tables = run(*indirect_options, "--indirect-table", "1014:1", "--indirect-table", "1024:1",
                  *indirect_words)
assert from_tables.returncode == 0, from_tables.stderr
assert from_tables.stdout == seeded.stdout

for options, diagnostic in (
    (("--indirect-table", "1014:1"), b"requires --entry"),
    ((*indirect_options, "--indirect-table", "1016:1"), b"invalid indirect table"),
    ((*indirect_options, "--indirect-table", "1014:0"), b"invalid indirect table"),
    ((*indirect_options, "--indirect-table", "1014:1x"), b"invalid indirect table"),
    ((*indirect_options, "--indirect-table", "0FFC:1"), b"indirect table outside input"),
    ((*indirect_options, "--indirect-table", "102C:2"), b"indirect table outside input"),
    ((*indirect_options, "--indirect-table", "1014:4294967295"), b"indirect table outside input"),
    ((*indirect_options, "--indirect-table", "1000:1"), b"indirect target outside input"),
):
    result = run(*options, *indirect_words)
    assert result.returncode == 1, result
    assert diagnostic in result.stderr, result.stderr
    assert not result.stdout, result.stdout

odd_pointer = list(indirect_words)
odd_pointer[10] = "1019"
result = run(*indirect_options, "--indirect-table", "1014:1", *odd_pointer)
assert result.returncode == 1, result
assert b"invalid indirect target" in result.stderr
assert not result.stdout, result.stdout

# Include a backward destination, a forward destination and a table address
# aligned to two bytes but not four. The table occupies the last four bytes.
relative_words = ("000B", "0009", "000B", "0009", "FFFF", "000B", "0009", "FFF8", "0002")
relative_options = ("--base", "1000", "--entry", "1004", "--indirect-table-rel16")
relative_table = run(*relative_options, "100E:2:1008", *relative_words)
assert relative_table.returncode == 0, relative_table.stderr
assert b"instruction_0:" in relative_table.stdout
assert b"instruction_5:" in relative_table.stdout
assert b"instruction_7:" not in relative_table.stdout

mixed_words = (*relative_words, "000B", "0009", "FFFF", "1012", "0000")
mixed = run(*relative_options, "100E:2:1008", "--indirect-table", "1018:1", *mixed_words)
assert mixed.returncode == 0, mixed.stderr
assert b"instruction_0:" in mixed.stdout
assert b"instruction_5:" in mixed.stdout
assert b"instruction_9:" in mixed.stdout

for table, diagnostic in (
    ("100E:2", b"invalid indirect table"),
    ("100F:2:1008", b"invalid indirect table"),
    ("100E:3:1008", b"indirect table outside input"),
    ("100E:2:1009", b"invalid indirect target"),
    ("100E:2:0", b"indirect target outside input"),
):
    result = run(*relative_options, table, *relative_words)
    assert result.returncode == 1, result
    assert diagnostic in result.stderr, result.stderr
    assert not result.stdout, result.stdout

wrapped = run("--entry", "0", "--indirect-table-rel16", "4:1:FFFFFFFE", "000B", "0009", "0002")
assert wrapped.returncode == 0, wrapped.stderr
zero_base = run("--entry", "0", "--indirect-table-rel16", "4:1:0", "000B", "0009", "0000")
assert zero_base.returncode == 0, zero_base.stderr

# A supplied target can also enter an already reachable block after r1 is set.
boundary_words = ("E10E", "412B", "0009", "FFFF", "FFFF", "FFFF", "FFFF", "000B", "0009")
without_boundary = run("--entry", "0", *boundary_words)
with_boundary = run("--entry", "0", "--indirect-target", "2", *boundary_words)
assert without_boundary.returncode == 0, without_boundary.stderr
assert with_boundary.returncode == 0, with_boundary.stderr
assert b"instruction_7:" in without_boundary.stdout
assert b"instruction_7:" not in with_boundary.stdout

primary = run("--entry", "4", "--indirect-target", "0", "--indirect-target", "6",
              "000B", "0009", "E001", "0009")
assert primary.returncode == 0, primary.stderr
assert b"run_body(s, bus, 2);" in primary.stdout
assert b"instruction_0:" in primary.stdout
assert b"instruction_3:" in primary.stdout

for options, diagnostic in (
    (("--indirect-target", "1000"), b"requires --entry"),
    ((*indirect_options, "--indirect-target", "1019"), b"invalid indirect target"),
    ((*indirect_options, "--indirect-target", "0FFE"), b"indirect target outside input"),
    ((*indirect_options, "--indirect-target", "1030"), b"indirect target outside input"),
    ((*indirect_options, "--indirect-target", "100A"), b"illegal instruction at instruction 5"),
):
    result = run(*options, *indirect_words)
    assert result.returncode == 1, result
    assert diagnostic in result.stderr, result.stderr
    assert not result.stdout, result.stdout

for flags in ((), ("--readonly-literals",)):
    result = run("--base", "1000", "--entry", "1000", *flags, *indirect_words)
    assert result.returncode == 0, result.stderr
    assert (b"instruction_12:" in result.stdout) == bool(flags)
    assert (b"instruction_20:" in result.stdout) == bool(flags)
    assert b"instruction_18:" not in result.stdout
    reported = run(*indirect_options, "--report-flow", *flags, *indirect_words)
    assert reported.returncode == 0, reported.stderr
    assert reported.stdout == result.stdout
    expected = [b"flow indirect=2", b"flow 0x1002 jsr local 0x1018", b"flow 0x101a jmp local 0x1028"]
    if not flags:
        expected = [b"flow indirect=1", b"flow 0x1002 jsr dynamic"]
    assert reported.stderr.splitlines() == expected, reported.stderr

for opcode, classification in (("E100", b"outside 0x0"), ("E101", b"unaligned 0x1")):
    report = run(*indirect_options, "--report-flow", opcode, "412B", "0009")
    assert report.returncode == 0, report.stderr
    assert report.stderr.splitlines() == [b"flow indirect=1", b"flow 0x1002 jmp " + classification]

report_without_entry = run("--report-flow", "0009")
assert report_without_entry.returncode == 1, report_without_entry
assert b"requires --entry" in report_without_entry.stderr

immediate = run("--entry", "0", "E10C", "7102", "410B", "0009", "000B", "0009", "FFFF", "000B", "0009")
assert immediate.returncode == 0, immediate.stderr
assert b"instruction_7:" in immediate.stdout

relative = run("--entry", "4", "000B", "0009", "E1F6", "0123", "0009")
assert relative.returncode == 0, relative.stderr
assert b"instruction_0:" in relative.stdout

signed_literal = run("--entry", "4", "--readonly-literals", "000B", "0009", "9101", "0123", "0009", "FFF6")
assert signed_literal.returncode == 0, signed_literal.stderr
assert b"instruction_0:" in signed_literal.stdout
assert b"instruction_5:" not in signed_literal.stdout

indexed_words = ("C703", "E100", "021E", "420B", "0009", "000B", "0009", "FFFF", "0014", "0000", "000B", "0009")
indexed = run("--entry", "0", "--readonly-literals", *indexed_words)
assert indexed.returncode == 0, indexed.stderr
assert b"instruction_10:" in indexed.stdout
assert b"instruction_8:" not in indexed.stdout

out_of_range = run("--entry", "0", "--readonly-literals", "E10E", "910E", "410B",
                   "0009", "000B", "0009", "FFFF", "000B", "0009")
assert out_of_range.returncode == 0, out_of_range.stderr
assert b"instruction_7:" not in out_of_range.stdout

for load, jump, target in (("6212", "422B", 12), ("5211", "422B", 14),
                           ("8512", "402B", 14), ("6116", "412B", 12)):
    image_words = ("E110", load, jump, "0009", "FFFF", "FFFF", "FFFF", "FFFF",
                   "0018", "0000", "001C", "0000", "000B", "0009", "000B", "0009")
    for options in ((), ("--readonly-literals",)):
        result = run("--entry", "0", *options, *image_words)
        assert result.returncode == 0, result.stderr
        assert (f"instruction_{target}:".encode() in result.stdout) == bool(options)

for source in ("E112", "E11C"):
    invalid_load = run("--entry", "0", "--readonly-literals", "--report-flow",
                       source, "6212", "422B", "0009", "FFFF", "FFFF", "FFFF", "FFFF",
                       "0000", "0018", "0000", "FFFF", "000B", "0009", "0018")
    assert invalid_load.returncode == 0, invalid_load.stderr
    assert b"flow 0x4 jmp dynamic" in invalid_load.stderr
    assert b"instruction_12:" not in invalid_load.stdout

# The post-increment is known even when the value loaded from RAM is unknown.
increment = run("--entry", "0", "E110", "6216", "412B", "0009", "FFFF", "FFFF", "FFFF", "FFFF",
                "0018", "0000", "000B", "0009")
assert increment.returncode == 0, increment.stderr
assert b"instruction_10:" in increment.stdout
assert b"instruction_8:" not in increment.stdout

signed_word = run("--entry", "4", "--readonly-literals", "--report-flow",
                  "000B", "0009", "E110", "6211", "0223", "0009", "FFFF", "FFFF", "FFF4")
assert signed_word.returncode == 0, signed_word.stderr
assert b"flow 0x8 braf local 0x0" in signed_word.stderr
assert b"instruction_0:" in signed_word.stdout

# Both paths reach the indirect branch, and only one sets its register.
from_merge = run("--entry", "0", "8900", "E10E", "410B", "0009", "000B", "0009", "FFFF", "000B", "0009")
assert from_merge.returncode == 0, from_merge.stderr
assert b"instruction_7:" not in from_merge.stdout

# The second path jumps into the first just after r1 is assigned. Exercise
# both scan orders so discovery does not depend on the addresses of the paths.
for entry, image_words, unproven in (
    ("0", ("8903", "E10E", "410B", "0009", "000B", "E204", "422B", "0009", "0009"), 7),
    ("0", ("8903", "E20C", "422B", "0009", "FFFF", "E114", "410B", "0009", "000B", "0009", "000B", "0009"), 10),
):
    result = run("--entry", entry, *image_words)
    assert result.returncode == 0, result.stderr
    assert f"instruction_{unproven}:".encode() not in result.stdout
    report = run("--entry", entry, "--report-flow", *image_words)
    assert report.returncode == 0, report.stderr
    assert report.stdout == result.stdout
    assert b"jsr dynamic" in report.stderr
    assert f"local 0x{2 * unproven:x}".encode() not in report.stderr

# A target discovered through the other path adds a direct edge into the
# middle of a reachable block. That edge invalidates the constant at its JMP.
for first_path, second_path, branch, dynamic_pc in (
    (("E11E", "412B"), ("E216", "422B"), "AFF5", "4"),
    (("E216", "422B"), ("E11E", "412B"), "AFFB", "10"),
):
    prefix = ("8905", *first_path, "0009", "FFFF", "FFFF", "FFFF", *second_path, "0009",
              "FFFF", branch, "0009", "FFFF", "FFFF")
    for suffix in (("FFFF",), ("000B", "0009")):
        result = run("--entry", "0", "--report-flow", *prefix, *suffix)
        assert result.returncode == 0, result.stderr
        assert f"flow 0x{dynamic_pc} jmp dynamic".encode() in result.stderr
        assert b"instruction_15:" not in result.stdout

known_invalid = run("--entry", "0", "--report-flow", "E106", "412B", "0009", "FFFF")
assert known_invalid.returncode == 1, known_invalid
assert b"illegal instruction at instruction 3" in known_invalid.stderr
assert not known_invalid.stdout

# Removing a speculative branch must also remove the join it introduced
# in a separate block that is still reachable through an explicit entry.
stale_boundary = ("8905", "E11E", "412B", "0009", "FFFF", "FFFF", "FFFF", "E216", "422B",
                  "0009", "FFFF", "AFF5", "0009", "FFFF", "FFFF", "A003", "0009", "FFFF",
                  "FFFF", "E132", "412B", "0009", "FFFF", "FFFF", "FFFF")
boundary_options = ("--entry", "0", "--indirect-target", "26", "--report-flow")
valid_target = run(*boundary_options, *stale_boundary, "000B", "0009")
assert valid_target.returncode == 0, valid_target.stderr
assert b"instruction_25:" in valid_target.stdout
assert b"flow 0x28 jmp local 0x32" in valid_target.stderr
invalid_target = run(*boundary_options, *stale_boundary, "FFFF")
assert invalid_target.returncode == 1, invalid_target
assert b"illegal instruction at instruction 25" in invalid_target.stderr

# This join invalidates the inference that discovered the join itself.
# Revalidation must settle on dynamic dispatch rather than retrying forever.
cyclic = run("--entry", "0", "--report-flow", "E108", "412B", "0009", "FFFF", "AFFB", "0009")
assert cyclic.returncode == 0, cyclic.stderr
assert b"flow 0x2 jmp dynamic" in cyclic.stderr
assert b"instruction_4:" not in cyclic.stdout

bounded_table = ("C704", "6103", "6022", "C901", "4008", "031E", "432B", "0009", "FFFF", "FFFF",
                 "001C", "0000", "0020", "0000", "000B", "0009", "000B", "0009")
for flags in ((), ("--readonly-literals",)):
    result = run("--entry", "0", "--report-flow", *flags, *bounded_table)
    assert result.returncode == 0, result.stderr
    assert (b"instruction_14:" in result.stdout) == bool(flags)
    assert (b"instruction_16:" in result.stdout) == bool(flags)
    assert (b"candidates 0x20 0x1c" if flags else b"jmp dynamic") in result.stderr

for mask, recognized in (("C90F", True), ("C91F", False)):
    large_table = (*bounded_table[:3], mask, *bounded_table[4:10],
                   *("0094", "0000") * 32, "000B", "0009")
    result = run("--entry", "0", "--readonly-literals", "--report-flow", *large_table)
    assert result.returncode == 0, result.stderr
    assert (b"instruction_74:" in result.stdout) == recognized
    register_mask = (*large_table[:3], "E4" + mask[-2:], "2049", *large_table[4:8], "FFFF",
                     *large_table[10:])
    result = run("--entry", "0", "--readonly-literals", "--report-flow", *register_mask)
    assert result.returncode == 0, result.stderr
    assert (b"instruction_74:" in result.stdout) == recognized

for mask, recognized in (("E401", True), ("E4FF", False)):
    register_mask = (*bounded_table[:3], mask, "2049", *bounded_table[4:8], "FFFF", *bounded_table[10:])
    result = run("--entry", "0", "--readonly-literals", "--report-flow", *register_mask)
    assert result.returncode == 0, result.stderr
    assert (b"candidates 0x20 0x1c" in result.stderr) == recognized
    assert (b"instruction_14:" in result.stdout) == recognized
    assert (b"instruction_16:" in result.stdout) == recognized

reversed_mask = (*bounded_table[:2], "6422", "E001", "2049", *bounded_table[4:8], "FFFF",
                 *bounded_table[10:])
self_mask = (*bounded_table[:4], "2009", *bounded_table[4:8], "FFFF", *bounded_table[10:])
for image_words in (reversed_mask, self_mask):
    result = run("--entry", "0", "--readonly-literals", "--report-flow", *image_words)
    assert result.returncode == 0, result.stderr
    assert b"candidates 0x20 0x1c" in result.stderr

# Adding the same register to itself can select slots 0 and 2, never slot 1.
doubled_index = ("C705", "6103", "6022", "C901", "300C", "4008", "031E", "432B", "0009",
                 "FFFF", "FFFF", "FFFF", "0024", "0000", "0028", "0000", "002C", "0000",
                 "000B", "0009", "FFFF", "FFFF", "000B", "0009")
result = run("--entry", "0", "--readonly-literals", "--report-flow", *doubled_index)
assert result.returncode == 0, result.stderr
assert b"candidates 0x2c 0x24" in result.stderr
assert b"instruction_20:" not in result.stdout

# Two finite, correlated registers cannot share a set bit after the shift.
# With no shift, both outcomes remain possible and the transfer stays dynamic.
for shift, expected in (("4400", b"local 0x10"), ("0009", b"dynamic")):
    result = run("--entry", "0", "--report-flow", "C901", "6403", shift, "2049",
                 "4008", "7010", "402B", "0009", "000B", "0009")
    assert result.returncode == 0, result.stderr
    assert b"flow 0xc jmp " + expected in result.stderr

# Both forms of OR and XOR can build a jump address from known bits.
for prefix in (("E004", "CB08", "0009"), ("E004", "CA08", "0009"),
               ("E004", "E108", "201B"), ("E004", "E108", "201A"),
               ("200A", "700C", "0009")):
    result = run("--entry", "0", "--report-flow", *prefix, "402B", "0009",
                 "FFFF", "000B", "0009")
    assert result.returncode == 0, result.stderr
    assert b"flow 0x6 jmp local 0xc" in result.stderr

for prefix in (("E014", "E108", "3018"), ("3008", "700C", "0009"),
               ("E0F4", "600B", "0009"), ("E0F3", "6007", "0009")):
    result = run("--entry", "0", "--report-flow", *prefix, "402B", "0009",
                 "FFFF", "000B", "0009")
    assert result.returncode == 0, result.stderr
    assert b"flow 0x6 jmp local 0xc" in result.stderr

for prefix in (("E018", "4001", "0009"), ("E030", "4009", "0009"),
               ("E00C", "4018", "4019"), ("E00C", "4028", "4029"),
               ("E0FE", "4021", "700D"), ("E006", "4020", "0009")):
    result = run("--entry", "0", "--report-flow", *prefix, "402B", "0009",
                 "FFFF", "000B", "0009")
    assert result.returncode == 0, result.stderr
    assert b"flow 0x6 jmp local 0xc" in result.stderr, result.stderr

# A negative immediate checks high-bit clearing and sign propagation.
for prefix, expected in (
    (("E0FF", "600C", "CAF3"), b"local 0xc"),   # EXTU.B
    (("E0FF", "600D", "0009"), b"unaligned 0xffff"),  # EXTU.W
    (("E0F4", "600E", "600B"), b"local 0xc"),   # EXTS.B
    (("E0F4", "600F", "600B"), b"local 0xc"),   # EXTS.W
    (("E006", "4004", "0009"), b"local 0xc"),   # ROTL
    (("E018", "4005", "0009"), b"local 0xc"),   # ROTR
):
    result = run("--entry", "0", "--report-flow", *prefix, "402B", "0009",
                 "FFFF", "000B", "0009")
    assert result.returncode == 0, result.stderr
    assert b"flow 0x6 jmp " + expected in result.stderr, (prefix, result.stderr)

for prefix in (("E007", "E101", "401D", "0009"), ("E01C", "E1FF", "401D", "0009"),
               ("E0FE", "E1E0", "401C", "700F"), ("E0FE", "E1E0", "401D", "700E"),
               ("E0FF", "400C", "700F", "0009")):
    result = run("--entry", "0", "--report-flow", *prefix, "402B", "0009",
                 "FFFF", "000B", "0009")
    assert result.returncode == 0, result.stderr
    assert b"flow 0x8 jmp local 0xe" in result.stderr, (prefix, result.stderr)

for prefix in (("E00E", "4018", "6008", "0009"), ("E00E", "4028", "6009", "0009"),
               ("E00E", "4028", "E100", "201D"),
               ("E00E", "4028", "200D", "0009")):
    result = run("--entry", "0", "--report-flow", *prefix, "402B", "0009",
                 "FFFF", "000B", "0009")
    assert result.returncode == 0, result.stderr
    assert b"flow 0x8 jmp local 0xe" in result.stderr, (prefix, result.stderr)

for flags, expected in (((), b"dynamic"), (("--readonly-literals",), b"local 0xc")):
    # The last byte at odd address 0x11 is -4, sign-extended by MOV.B.
    result = run("--entry", "0", "--report-flow", *flags, "E111", "6010", "7010",
                 "402B", "0009", "FFFF", "000B", "0009", "FC00")
    assert result.returncode == 0, result.stderr
    assert b"flow 0x6 jmp " + expected in result.stderr, result.stderr

no_entry = run("--readonly-literals", "0009")
assert no_entry.returncode == 1, no_entry
assert b"requires --entry" in no_entry.stderr
