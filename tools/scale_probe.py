# SPDX-License-Identifier: GPL-3.0-only
"""Instrument a private copy of the exact compiler-emitted leaf, including its real pop-PC."""
from pathlib import Path
import re
import sys

source = Path(sys.argv[1]).read_text()
body = re.search(r"^scale:[^\n]*\n(.*?)^\.Lfunc_end\d+:",
                 source, re.MULTILINE | re.DOTALL).group(1)
push = "[--sp] = {rets, r6-r4}"
pop = "{pc, r6-r4} = [sp++]"
instructions = [line.split(";")[0].strip() for line in body.splitlines()]
instructions = [line for line in instructions if line and not line.endswith(":")]
if (instructions[0] != push or instructions[-1] != pop or
        any(re.search(r"\b(sp|rets|pc|rts|call)\b", line) for line in instructions[1:-1])):
    sys.exit("scale frame changed: verify saved RETS location and all exits before tracing")

# Four saved words, with RETS at SP+12. r2/r3 are scratch at entry and exit.
# Publish the phase last. r0 (sample/result), r1 (Master at entry) and RETS stay intact.
enter = """
    r2 = scale_sample
    [r2+0] = 0
    csync
    r3 = sp
    r3 += 12
    [r2+4] = r3
    r3 = rets
    [r2+8] = r3
    r3 = [sp+12]
    [r2+12] = r3
    csync
    [r2+0] = 1"""
leave = """r2 = scale_sample
    r3 = [sp+12]
    [r2+16] = r3
    csync
    [r2+0] = 2
    csync
    """
body = body.replace(push, push + enter).replace(pop, leave + pop)
Path(sys.argv[2]).write_text(
    '.section .text.scale_traced,"ax",@progbits\n.globl scale_traced\n'
    '.type scale_traced,@function\n.p2align 1\nscale_traced:\n' + body +
    '.size scale_traced, .-scale_traced\n')
