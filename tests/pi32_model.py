"""Execute the pi32v2 integer and float32 subset used in M5 via the vendor disassembler.

The model takes only the bytes copied into executable SRAM and the entry offset.
Translate once per distinct text image. Reject unknown instructions.
"""
import ctypes
import os
from pathlib import Path
import re
import subprocess


def translate(code, entry, work):
    tc = Path(os.environ.get("JIELI_TOOLCHAIN", Path.home()/".jieli/toolchain"))
    (work/"text.bin").write_bytes(code)
    (work/"text.S").write_text('.text\n.globl module\n.type module,@function\nmodule:\n'
                               '.incbin "text.bin"\n.size module, .-module\n')
    subprocess.run([tc/"pi32v2/bin/clang", "-target", "pi32v2", "-c", "text.S", "-o", "text.o"],
                   cwd=work, check=True)
    dis = subprocess.check_output([tc/"common/bin/objdump", "-d", "-mcpu=r3", "-mattr=+fprev1", "text.o"], cwd=work, text=True)
    output = ['#include <stdint.h>', '#include <string.h>',
              'static float F(uint32_t u){float f;memcpy(&f,&u,4);return f;}',
              'static uint32_t U(float f){uint32_t u;memcpy(&u,&f,4);return u;}',
              'void process(void *state, const uint8_t *params, int32_t *pcm, unsigned frames) {',
              'uint32_t mem[256]={0}, sp=1024, tmp, ' + ','.join(f'r{i}=0' for i in range(16)) + ';',
              'memcpy(mem,state,512); memcpy(mem+128,params,8); memcpy(mem+160,pcm,frames*8);',
              f'r0=0; r1=512; r2=640; r3=frames; goto pc_{entry:x};']
    arg = r'(?:r(?:1[0-5]|[0-9])|sp|-?(?:0x[0-9a-fA-F]+|[0-9]+))'
    memory = rf'(b?)\[({arg})(?:\+({arg})(?:<<(\d))?)?\]'
    def operand(expr):
        if re.fullmatch(arg, expr):
            return expr
        m = re.fullmatch(memory, expr)
        if not m:
            raise ValueError(expr)
        byte, base, index, shift = m.groups()
        addr = f'({base}+({index or 0}<<{shift or 0}))'
        return f'((uint8_t*)mem)[{addr}]' if byte else f'mem[{addr}/4]'
    def statement(ins):
        if ins == '[--sp] = {rets, r15-r4}':
            return 'sp -= 52;'  # Caller-saved context is outside the test ABI.
        if ins in ('rts', '{pc, r15-r4} = [sp++]'):
            return 'memcpy(state,mem,512); memcpy(pcm,mem+160,frames*8); return;'
        shift = re.fullmatch(r'(\[.+\]) >>>= (\d+)', ins)
        if shift:
            ptr, bits = shift.groups()
            loc = operand(ptr)
            return f'{loc} = (int32_t){loc} >> {bits};'
        loop = re.fullmatch(r'if \(--(r\d+) != 0\) goto -?\d+ <.* : ([a-f0-9]+) >', ins)
        if loop:
            reg, addr = loop.groups()
            return f'if (--{reg}) goto pc_{addr};'
        test = re.fullmatch(rf'if \(\(({arg}) & ({arg})\) != 0\) goto -?\d+ <.* : ([a-f0-9]+) >', ins)
        if test:
            a, mask, target = test.groups()
            return f'if ({a} & {mask}) goto pc_{target};'
        pair = re.fullmatch(r'(r\d+)_(r\d+) = d(\[.+\])', ins)
        if pair:
            hi, lo, addr = pair.groups()
            return f'{lo} = {operand(addr)}; {hi} = *(&{operand(addr)}+1);'
        pre = re.fullmatch(r'(r\d+) = \[\+\+(r\d+)=(r\d+)\]', ins)
        if pre:
            dst, base, step = pre.groups()
            return f'{base} += {step}; {dst} = mem[{base}/4];'
        post = re.fullmatch(r'\[(r\d+)\+\+=(\d+)\] = (r\d+)', ins)
        if post:
            base, step, src = post.groups()
            return f'mem[{base}/4] = {src}; {base} += {step};'
        if ins.startswith('goto '):
            return 'goto pc_' + re.fullmatch(r'goto -?\d+ <.* : ([a-f0-9]+) >', ins)[1] + ';'
        branch = re.fullmatch(rf'if([sf]?) \(({arg}) (u?[<>=!]=?|==) ({arg})\) (.*)', ins)
        if branch:
            signed, a, op, b, dest = branch.groups()
            cast = '(int32_t)' if signed else ''
            action = '{' if dest == '{' else 'goto pc_' + re.fullmatch(r'goto -?\d+ <.* : ([a-f0-9]+) >', dest)[1] + ';'
            if signed == 'f':
                unordered = op.startswith('u')
                cond = f'F({a}) {op.lstrip("u")} F({b})'
                if unordered: cond += f' || __builtin_isunordered(F({a}),F({b}))'
                return f'if ({cond}) {action}'
            return f'if ({cast}{a} {op} {cast}{b}) {action}'
        ins = ins.split(' <module+')[0].replace(' (u)', '').replace(' (s)', '')
        lhs, op, rhs = re.fullmatch(r'(.+?) (\+=|\*=|=) (.+)', ins).groups()
        conv = re.fullmatch(r'(utof|itof|ftoi)\((r\d+)\)(?: \(trunc\))?',rhs)
        if conv:
            kind, a = conv.groups()
            rhs = {'utof': f'U((float){a})', 'itof': f'U((float)(int32_t){a})',
                   'ftoi': f'(uint32_t)(int32_t)F({a})'}[kind]
            return f'{lhs} = {rhs};'
        fp = re.fullmatch(rf'({arg}) ([-+*/]) ({arg}) \(f\)', rhs)
        if fp:
            a, operator, b = fp.groups()
            return f'{lhs} = U(F({a}) {operator} F({b}));'
        calc = re.fullmatch(rf'({arg}) (>>>|<<|\+|-|\*|/|&) ({arg})', rhs)
        limit = re.fullmatch(rf's(max|min)\(({arg}), ({arg})\)', rhs)
        if calc:
            a, operator, b = calc.groups()
            if operator == '>>>': rhs = f'(int32_t){a} >> {b}'
            elif operator == '/': rhs = f'(int32_t){a} / (int32_t){b}'
            else: rhs = f'{a} {operator} {b}'
        elif limit:
            kind, a, b = limit.groups()
            cmp = '>' if kind == 'max' else '<'
            rhs = f'(int32_t){a} {cmp} (int32_t){b} ? {a} : {b}'
        else:
            rhs = operand(rhs)
        return f'{operand(lhs)} {op} {rhs};'
    decoded = bytearray()
    parallel = None
    for line in dis.splitlines():
        if line.strip() == '}':
            output.append('}')
            continue
        m = re.fullmatch(r'\s*([0-9a-f]+):\s+((?:[0-9a-f]{2} )+)\s+(.+)', line)
        if not m:
            continue
        addr, raw, ins = m.groups()
        assert int(addr,16) == len(decoded)
        decoded.extend(bytes.fromhex(raw))
        ins = re.sub(r' # <module[^>]*>', ' #', ins)
        if ins.endswith(' #'):
            # Both issue slots read their operands before either writes back.
            first = statement(ins[:-2].strip())
            m = re.fullmatch(r'(r\d+) = (.+);', first)
            if not m: raise ValueError(first)
            parallel, rhs = m.groups()
            output.append(f'pc_{addr}: tmp = {rhs};')
            continue
        result = statement(ins.strip())
        output.append(f'pc_{addr}: {result}')
        if parallel:
            output.append(f'{parallel} = tmp;')
            parallel = None
    assert decoded == code and parallel is None
    (work/"model.c").write_text('\n'.join(output + ['}']))
    library = work/"model.so"
    subprocess.run([os.environ.get("CC","cc"), "-std=c11", "-ffp-contract=off", "-O2", "-fPIC", "-shared",
                    "model.c", "-o", library], cwd=work, check=True)
    return ctypes.CDLL(str(library))
