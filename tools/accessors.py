#!/usr/bin/env python3
"""Generate C for the branch-free register accessors of one vendor object.

Usage: tools/accessors.py <library>/<object> --prefix pwr_hal --block WIFI_PWR=0x600ad000 [--write]

The tool evaluates each branch-free function bit by bit from its disassembly.
It recognises setting and clearing bits, writing a field from the argument,
whole register writes and field reads. It names each field after the function
that touches it, so pwr_hal_set_lpclk_sync_enable() sets WIFI_PWR_LPCLK_SYNC_EN.
It tries a few C spellings of each function and keeps the first that matches.
Without --write it prints a report. With --write it creates
src/<library>/<object>.c and include/<object>_reg.h holding only the matches,
in vendor order. The output is a starting point for hand editing.
"""
import argparse
import os
import pathlib
import re
import subprocess
import sys

from elftools.elf.elffile import ELFFile

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import match  # noqa: E402


class Unsupported(Exception):
    pass


ZERO, ONE = 0, 1


def const_bits(value):
    return [(value >> i) & 1 for i in range(32)]


def bits_const(bits):
    if all(b in (0, 1) for b in bits):
        return sum(b << i for i, b in enumerate(bits))
    return None


class Sym:
    def __init__(self, name, offset):
        self.name, self.offset = name, offset


def functions_in_order(path):
    with path.open('rb') as handle:
        elf = ELFFile(handle)
        found = []
        for symbol in elf.get_section_by_name('.symtab').iter_symbols():
            if symbol['st_info']['type'] == 'STT_FUNC':
                section = elf.get_section(symbol['st_shndx']).name
                found.append((symbol['st_shndx'], symbol.name, section, symbol['st_info']['bind']))
        found.sort()
        return [(name, section, bind) for _, name, section, bind in found]


def disassemble(library, path, function):
    text = subprocess.run([match.tool(library, 'objdump'), '-dr', '--no-show-raw-insn',
                           f'--disassemble={function}', str(path)], capture_output=True, text=True).stdout
    insns, active = [], False
    for line in text.splitlines():
        if re.match(rf'^[0-9a-f]+ <{re.escape(function)}>:', line):
            active = True
            continue
        if line.startswith('Disassembly of section'):
            active = False
        if not active or not line.strip():
            continue
        reloc = re.match(r'^\s+[0-9a-f]+: (R_RISCV_\w+)\s+(\S+)', line)
        if reloc:
            if reloc[1] != 'R_RISCV_RELAX':
                insns[-1][2].append((reloc[1], reloc[2]))
            continue
        if re.match(r'^[0-9a-f]+ <', line):
            raise Unsupported('branch target')
        m = re.match(r'^\s*[0-9a-f]+:\s+(\S+)\s*(.*?)\s*(#.*)?$', line)
        if m:
            insns.append((m[1], [o.strip() for o in m[2].split(',')] if m[2] else [], []))
    return insns


def evaluate(insns):
    """Return the list of accesses, in program order, and the bits of a0 at the return.

    A load is ('load', width, address, index) and gives bits ('r', index, bit).
    A store is ('store', width, address, bits). Arguments give bits ('a', n, bit).
    """
    regs = {'zero': const_bits(0), 'sp': Sym('__sp', 0)}
    for n in range(8):
        regs[f'a{n}'] = [('a', n, i) for i in range(32)]
    for name in ['ra'] + [f's{n}' for n in range(12)]:
        regs[name] = [('s', name, i) for i in range(32)]
    accesses = []
    stack = {}
    written = set()
    pending_call = None

    def get(r):
        if r not in regs:
            raise Unsupported(f'read of {r}')
        return regs[r]

    def call(target):
        nargs = 0
        while f'a{nargs}' in written:
            nargs += 1
        index = len(accesses)
        accesses.append(('call', target, [regs[f'a{n}'] for n in range(nargs)]))
        for r in [f'a{n}' for n in range(8)] + [f't{n}' for n in range(7)]:
            regs.pop(r, None)
        regs['a0'] = [('c', index, i) for i in range(32)]
        written.clear()

    def address(base, off, sym):
        if sym:
            if not isinstance(base, Sym):
                raise Unsupported('symbol offset on a value')
            return Sym(*split_sym(sym))
        if isinstance(base, Sym):
            return Sym(base.name, base.offset + off)
        value = bits_const(base)
        if value is None:
            raise Unsupported('computed address')
        return (value + off) & 0xffffffff

    for mnem, ops, relocs in insns:
        sym = None
        for kind, target in relocs:
            if kind in ('R_RISCV_HI20', 'R_RISCV_LO12_I', 'R_RISCV_LO12_S'):
                sym = target
            elif kind == 'R_RISCV_CALL' and mnem == 'auipc':
                pending_call = target
            else:
                raise Unsupported(kind)
        sources = ops[1:] if mnem not in ('sw', 'sh', 'sb') else ops
        for op in sources:
            m = re.match(r'^(?:-?\d+\()?(a[0-7])\)?$', op)
            if m:
                written.discard(m[1])
        if ops and mnem not in ('sw', 'sh', 'sb') and re.match(r'^a[0-7]$', ops[0]):
            written.add(ops[0])
        if mnem == 'auipc':
            if not pending_call:
                raise Unsupported('auipc')
            continue
        if mnem in ('jalr', 'jr') and pending_call:
            call(pending_call)
            pending_call = None
            if mnem == 'jr':
                return accesses, None
            continue
        if mnem == 'ret':
            return accesses, regs.get('a0')
        if mnem == 'lui':
            regs[ops[0]] = Sym(*split_sym(sym)) if sym else const_bits(int(ops[1], 0) << 12)
        elif mnem == 'li':
            regs[ops[0]] = const_bits(int(ops[1], 0))
        elif mnem == 'mv':
            regs[ops[0]] = get(ops[1]) if not sym else Sym(*split_sym(sym))
        elif mnem in ('addi', 'andi', 'ori', 'xori', 'slli', 'srli', 'srai'):
            a, imm = get(ops[1]), int(ops[2], 0)
            if sym or isinstance(a, Sym):
                if mnem != 'addi':
                    raise Unsupported('arithmetic on a symbol')
                regs[ops[0]] = Sym(*split_sym(sym)) if sym else Sym(a.name, a.offset + imm)
                continue
            regs[ops[0]] = alu(mnem.rstrip('i'), a, const_bits(imm))
        elif mnem in ('add', 'and', 'or', 'xor', 'sll', 'srl', 'sra', 'sub'):
            regs[ops[0]] = alu(mnem, get(ops[1]), get(ops[2]))
        elif mnem == 'not':
            regs[ops[0]] = alu('xor', get(ops[1]), const_bits(0xffffffff))
        elif mnem in ('lw', 'lh', 'lhu', 'lb', 'lbu'):
            m = re.match(r'(-?\d+)\((\w+)\)', ops[1])
            addr = address(get(m[2]), int(m[1]), sym)
            if isinstance(addr, Sym) and addr.name == '__sp':
                if addr.offset not in stack or mnem != 'lw':
                    raise Unsupported('stack read')
                regs[ops[0]] = stack[addr.offset]
                continue
            index = len(accesses)
            accesses.append(('load', mnem, addr, index))
            width = {'w': 32, 'h': 16, 'b': 8}[mnem[1]]
            bits = [('r', index, i) for i in range(width)]
            fill = 0 if mnem.endswith('u') or width == 32 else bits[-1]
            regs[ops[0]] = bits + [fill] * (32 - width)
        elif mnem in ('sw', 'sh', 'sb'):
            m = re.match(r'(-?\d+)\((\w+)\)', ops[1])
            value = get(ops[0])
            addr = address(get(m[2]), int(m[1]), sym)
            if isinstance(addr, Sym) and addr.name == '__sp':
                if mnem != 'sw':
                    raise Unsupported('narrow stack store')
                stack[addr.offset] = value
                continue
            if isinstance(value, Sym):
                raise Unsupported('stores an address')
            accesses.append(('store', mnem, addr, value))
        else:
            raise Unsupported(mnem)
    raise Unsupported('no return')


def split_sym(text):
    m = re.match(r'^(.+?)(?:\+0x([0-9a-f]+))?$', text)
    return m[1], int(m[2], 16) if m[2] else 0


def alu(name, a, b):
    if isinstance(a, Sym) or isinstance(b, Sym):
        raise Unsupported('arithmetic on a symbol')
    if name in ('sll', 'srl', 'sra'):
        shift = bits_const(b)
        if shift is None:
            raise Unsupported('variable shift')
        shift &= 31
        if name == 'sll':
            return [0] * shift + a[:32 - shift]
        fill = a[31] if name == 'sra' else 0
        return a[shift:] + [fill] * shift
    if name in ('add', 'sub'):
        x, y = bits_const(a), bits_const(b)
        if x is not None and y is not None:
            return const_bits(x + y if name == 'add' else x - y)
        if name == 'add' and y == 0:
            return a
        if name == 'add' and x == 0:
            return b
        raise Unsupported('arithmetic')
    out = []
    for p, q in zip(a, b):
        if name == 'and':
            out.append(0 if 0 in (p, q) else q if p == 1 else p if q == 1 else bad(p, q))
        elif name == 'or':
            out.append(1 if 1 in (p, q) else q if p == 0 else p if q == 0 else bad(p, q))
        else:
            if p in (0, 1) and q in (0, 1):
                out.append(p ^ q)
            elif q == 0:
                out.append(p)
            elif p == 0:
                out.append(q)
            else:
                raise Unsupported('xor of a value')
    return out


def bad(p, q):
    if p == q:
        return p
    raise Unsupported('two values in one bit')


def runs(positions):
    out, start = [], None
    for i in range(33):
        if i < 32 and i in positions:
            start = i if start is None else start
        elif start is not None:
            out.append((start, i - start))
            start = None
    return out


def mask(shift, width):
    return ((1 << width) - 1) << shift


def classify(accesses, a0):
    """Turn the accesses into statements: ('set', reg, mask), ('clear', reg, mask),
    ('field', reg, shift, width, arg, argshift, keep), ('write', reg, kind, value) and
    ('read', reg, shift, width)."""
    loads = {a[3]: a for a in accesses if a[0] == 'load'}
    used = set()
    statements = []
    for access in accesses:
        if access[0] == 'call':
            args = []
            for bits in access[2]:
                value = bits_const(bits) if not isinstance(bits, Sym) else None
                if value is not None:
                    args.append(('const', value))
                elif not isinstance(bits, Sym) and all(b == ('a', bits[0][1], i) for i, b in enumerate(bits)
                                                       if isinstance(bits[0], tuple)) and bits[0][0] == 'a':
                    args.append(('arg', bits[0][1]))
                else:
                    raise Unsupported('call argument')
            statements.append(('call', access[1], args))
            continue
        if access[0] != 'store':
            continue
        _, mnem, addr, bits = access
        if any(isinstance(b, tuple) and b[0] in ('s', 'c') for b in bits):
            raise Unsupported('stores a saved or returned value')
        if mnem != 'sw' or not isinstance(addr, int):
            raise Unsupported('narrow or global store')
        own = {b[1] for b in bits if isinstance(b, tuple) and b[0] == 'r'}
        if len(own) > 1:
            raise Unsupported('mixes two reads')
        if own:
            index = own.pop()
            if loads[index][2] != addr or loads[index][1] != 'lw':
                raise Unsupported('copies another register')
            used.add(index)
            kept = {i for i, b in enumerate(bits) if b == ('r', index, i)}
            if any(isinstance(b, tuple) and b[0] == 'r' and b != ('r', index, i) for i, b in enumerate(bits)):
                raise Unsupported('moves bits of the register')
        else:
            kept = set()
        changed = [i for i in range(32) if i not in kept]
        ones = {i for i in changed if bits[i] == 1}
        zeros = {i for i in changed if bits[i] == 0}
        argbits = {i: bits[i] for i in changed if isinstance(bits[i], tuple)}
        if not kept:
            if argbits:
                args = {b[1] for b in argbits.values()}
                shifts = {i - b[2] for i, b in argbits.items()}
                if len(args) != 1 or len(shifts) != 1 or ones:
                    raise Unsupported('complex write')
                (shift,) = shifts
                (start, width), = runs(set(argbits)) if len(runs(set(argbits))) == 1 else [(None, None)]
                if start is None:
                    raise Unsupported('split field')
                statements.append(('write_field', addr, start, width, args.pop(), start - shift))
            else:
                statements.append(('write_const', addr, bits_const(bits)))
            continue
        if argbits:
            if ones:
                raise Unsupported('field and bits at once')
            args = {b[1] for b in argbits.values()}
            shifts = {i - b[2] for i, b in argbits.items()}
            field = runs(set(argbits) | zeros)
            if len(args) != 1 or len(shifts) != 1 or len(field) != 1:
                raise Unsupported('complex field')
            (start, width), = field
            (shift,) = shifts
            if min(argbits) != start or start - shift != 0 or sorted(argbits) != list(range(start, start + len(argbits))):
                raise Unsupported('field from a shifted argument')
            statements.append(('field', addr, start, width, args.pop(), len(argbits)))
            continue
        if ones and zeros:
            statements.append(('rmw', addr, sum(1 << i for i in ones | zeros), sum(1 << i for i in ones)))
        elif ones:
            statements.append(('set', addr, sum(1 << i for i in ones)))
        elif zeros:
            statements.append(('clear', addr, sum(1 << i for i in zeros)))
    for index, load in loads.items():
        if index in used:
            continue
        if a0 is None:
            raise Unsupported('unused read')
    if any(a[0] == 'call' for a in accesses):
        if len(used) != len(loads):
            raise Unsupported('unused read')
        return statements, None
    if not any(s for s in statements) or not [a for a in accesses if a[0] == 'store']:
        if a0 is None:
            raise Unsupported('nothing returned')
        value = bits_const(a0)
        if value is not None:
            if [a for a in accesses if a[0] == 'load']:
                raise Unsupported('unused read')
            return statements, ('const', value)
        owners = {b[1] for b in a0 if isinstance(b, tuple)}
        if len(owners) != 1:
            raise Unsupported('complex result')
        index = owners.pop()
        load = loads.get(index)
        if load is None:
            if all(a0[i] == ('a', index, i) for i in range(32)) and not accesses:
                return statements, None
            raise Unsupported('returns an argument')
        if load[1] != 'lw' or not isinstance(load[2], int):
            raise Unsupported('narrow or global read')
        if len(loads) != 1:
            raise Unsupported('several reads')
        fieldbits = [i for i in range(32) if isinstance(a0[i], tuple)]
        width = len(fieldbits)
        shift = a0[0][2] if isinstance(a0[0], tuple) else None
        if shift is None or any(a0[i] != ('r', index, shift + i) for i in range(width)) or any(a0[i] != 0 for i in range(width, 32)):
            raise Unsupported('result is not a field')
        return statements, ('read', load[2], shift, width)
    if len(used) != len(loads):
        raise Unsupported('unused read')
    return statements, None


SECTION_MACROS = {'iram1': 'IRAM_SECTION', 'wifi0iram': 'WIFI_IRAM_SECTION',
                  'wifislprxiram': 'WIFI_SLP_RX_IRAM_SECTION', 'wifislpiram': 'WIFI_SLP_IRAM_SECTION', 'wifiextrairam': 'WIFI_EXTRA_IRAM_SECTION'}

VERBS = ('set', 'get', 'clear', 'clr', 'reset', 'enable', 'disable', 'is', 'map', 'unmap', 'select')


def field_name(function, prefixes, kind):
    name = function
    for prefix in prefixes:
        if name.startswith(prefix + '_'):
            name = name[len(prefix) + 1:]
            break
    verb, _, rest = name.partition('_')
    if verb not in VERBS:
        rest, verb = name, ''
    suffix = ''
    for tail in ('_enable', '_disable', '_en', '_dis'):
        if rest.endswith(tail):
            rest, suffix = rest[:-len(tail)], '_EN'
    if verb in ('enable', 'disable'):
        suffix = '_EN'
    if verb in ('clear', 'clr') and kind == 'set':
        suffix = '_CLR'
    if verb == 'reset' and kind == 'set':
        suffix = '_RST'
    return (rest + suffix).upper()


class Names:
    def __init__(self, blocks, registers, shared, known_registers, known_fields, known_bases):
        self.known_bases = known_bases
        self.blocks = blocks
        self.registers = dict(registers)
        self.shared = set(shared)
        self.known_registers = known_registers
        self.known_fields = known_fields
        self.used_registers = {}
        self.used_blocks = {}
        self.fields = {}
        self.headers = {'wifi_mac_reg.h'}
        self.calls = set()

    def block(self, addr):
        for name, base, size in self.blocks:
            if base <= addr < base + size:
                return name, base, size
        raise Unsupported(f'register {addr:#x} outside every block')

    def register(self, addr):
        if addr in self.known_registers:
            name, header = self.known_registers[addr]
            self.headers.add(header)
            return name
        block, base, size = self.block(addr)
        off = addr - base
        digits = max(3, len(f'{size - 1:x}'))
        name = self.registers.get(addr) or f'{block}_REG_{off:0{digits}X}'
        self.used_blocks[block] = base
        if block + '_BASE' in self.known_bases:
            self.headers.add(self.known_bases[block + '_BASE'])
        self.used_registers[name] = (addr, f'{block}_BASE + 0x{off:0{digits}x}')
        return name

    def field(self, name, addr, bits):
        regname = self.register(addr)
        for where in (self.shared if addr in self.shared else {addr}):
            if (where, bits) in self.known_fields:
                name, header = self.known_fields[(where, bits)]
                self.headers.add(header)
                return name, regname
        block = self.block(addr)[0]
        full = name if name.startswith(block) else f'{block}_{name}'
        group = regname
        if addr in self.shared:
            full = re.sub(r'((_AND)?_INTR?)?(_EN|_CLR)?$', '', full) + '_INT'
            group = 'interrupts'
        key = (group, bits)
        for existing_name, existing_key in self.fields.items():
            if existing_key == key:
                return existing_name, regname
        existing = self.fields.get(full)
        if existing and existing != key:
            full = f'{full}_{regname.rsplit("_", 1)[-1]}'
            existing = self.fields.get(full)
            if existing and existing != key:
                raise Unsupported(f'field name {full} used twice')
        self.fields[full] = key
        return full, regname


def spellings(function, section, bind, statements, result, names, prefix, nargs):
    """Yield candidate C texts for one function."""
    lines = []
    named = sum(1 for st in statements if st[0] in ('set', 'clear', 'rmw', 'field', 'write_field'))
    for statement in statements:
        kind, addr = statement[0], statement[1]
        if kind in ('set', 'clear', 'rmw') and (named > 1 or kind == 'rmw'):
            reg = names.register(addr)
            if kind == 'set':
                lines.append([f'{reg} |= {statement[2]:#010x};'])
            elif kind == 'clear':
                lines.append([f'{reg} &= ~{statement[2]:#010x};', f'{reg} &= {~statement[2] & 0xffffffff:#010x};'])
            else:
                lines.append([f'{reg} = ({reg} & ~{statement[2]:#010x}) | {statement[3]:#010x};',
                              f'{reg} = ({reg} & {~statement[2] & 0xffffffff:#010x}) | {statement[3]:#010x};'])
            continue
        if kind == 'call':
            args = []
            for arg in statement[2]:
                if arg[0] == 'const':
                    args.append(f'{arg[1]:#x}' if arg[1] > 9 else str(arg[1]))
                else:
                    args.append(f'arg{arg[1]}' if nargs > 1 else 'value')
            names.calls.add(statement[1])
            lines.append([f'{statement[1]}({", ".join(args)});'])
            continue
        if kind in ('set', 'clear'):
            field, reg = names.field(field_name(function, prefix, kind), addr, statement[2])
            lines.append([f'{reg} |= {field}_M;' if kind == 'set' else f'{reg} &= ~{field}_M;'])
        elif kind == 'field':
            _, _, start, width, arg, argwidth = statement
            field, reg = names.field(field_name(function, prefix, kind), addr, mask(start, width))
            value = f'arg{arg}' if nargs > 1 else 'value'
            if argwidth == width:
                lines.append([
                    f'WIFI_REG_SET_FIELD({reg}, {field}, {value});',
                    f'{reg} = ((value << {field}_S) & {field}_M) | ({reg} & ~{field}_M);'.replace('value', value),
                    f'{reg} = ({reg} & ~{field}_M) | ((value << {field}_S) & {field}_M);'.replace('value', value),
                ])
            else:
                raise Unsupported('partial field')
        elif kind == 'write_const':
            reg = names.register(addr)
            value = statement[2]
            lines.append([f'{reg} = {value:#x};' if value > 9 else f'{reg} = {value};'])
        elif kind == 'write_field':
            _, _, start, width, arg, shift = statement
            reg = names.register(addr)
            value = f'arg{arg}' if nargs > 1 else 'value'
            if start == 0 and width == 32:
                lines.append([f'{reg} = {value};'])
            else:
                field, reg = names.field(field_name(function, prefix, kind), addr, mask(start, width))
                lines.append([f'{reg} = (value & {field}_V) << {field}_S;'.replace('value', value),
                              f'{reg} = (value << {field}_S) & {field}_M;'.replace('value', value)])
    ret_type, returns = 'void', None
    if result and result[0] == 'const':
        ret_type, returns = 'uint32_t', [f'return {result[1]};']
    elif result and result[0] == 'read':
        _, addr, shift, width = result
        reg = names.register(addr)
        if width == 32:
            returns = [f'return {reg};']
        else:
            field, reg = names.field(field_name(function, prefix, 'read'), addr, mask(shift, width))
            returns = [f'return WIFI_REG_GET_FIELD({reg}, {field});']
        ret_type = 'uint32_t'
    if returns:
        lines.append(returns)
    params = ', '.join(f'uint32_t arg{n}' if nargs > 1 else 'uint32_t value' for n in range(nargs)) or 'void'
    attr = ''
    m = re.match(r'^\.(\w+)\.(\d+)$', section)
    if m and m[1] != 'text':
        macro = SECTION_MACROS.get(m[1])
        attr = f'{macro}({m[2]}) ' if macro else f'__attribute__((section(".{m[1]}.{m[2]}"))) '
    storage = 'static ' if bind == 'STB_LOCAL' else ''
    choices = [[]]
    for options in lines:
        choices = [c + [o] for c in choices for o in options]
    for choice in choices[:16]:
        body = '\n'.join('    ' + line for line in choice)
        yield f'{attr}{storage}{ret_type} {function}({params})\n{{\n{body}\n}}\n'


def argument_count(statements, result):
    args = [s[4] for s in statements if s[0] in ('field', 'write_field')]
    args += [a[1] for s in statements if s[0] == 'call' for a in s[2] if a[0] == 'arg']
    return max(args) + 1 if args else 0


def header_text(names):
    out = ['#pragma once', ''] + [f'#include "{h}"' for h in sorted(names.headers)] + ['']
    for block, base in sorted(names.used_blocks.items(), key=lambda x: x[1]):
        if block + '_BASE' not in names.known_bases:
            out.append(f'#define {block}_BASE 0x{base:08x}')
    out.append('')
    by_register = {}
    for field, (reg, bits) in names.fields.items():
        by_register.setdefault(reg, []).append((bits, field))
    known = {name: addr for addr, (name, _) in names.known_registers.items()}
    extra = [(reg, (known[reg], 'known')) for reg in by_register if reg in known]
    registers = sorted(list(names.used_registers.items()) + extra, key=lambda x: x[1][0])
    shared = [reg for reg, (addr, _) in registers if addr in names.shared]
    if 'interrupts' in by_register and not shared:
        registers.append(('interrupts', (1 << 40, None)))
    for reg, (addr, expr) in registers:
        if expr is None:
            out.append('/* Interrupt sources, at the same bit of each interrupt register. */')
        elif expr == 'known':
            out.append(f'/* Fields of {reg}. */')
        else:
            out.append(f'#define {reg} WIFI_MAC_REG({expr})')
        if addr in names.shared:
            if reg != shared[-1]:
                continue
            out.append('')
            out.append(f'/* Interrupt sources, each at the same bit of the {len(shared)} registers above. */')
            reg = 'interrupts'
        for bits, field in sorted(by_register.get(reg, []), reverse=True):
            out.append(f'#define {field}_M 0x{bits:08x}')
            shift = (bits & -bits).bit_length() - 1
            width = (bits >> shift).bit_length()
            if bits >> shift == (1 << width) - 1:
                out.append(f'#define {field}_V {(1 << width) - 1:#x}' if width > 1 else f'#define {field}_V 1')
                out.append(f'#define {field}_S {shift}')
        out.append('')
    return '\n'.join(out)


def known_names(directory, skip):
    """Read the registers and their _M fields defined in the headers, keyed by address."""
    bases, registers, fields, base_headers = {}, {}, {}, {}
    for path in sorted(directory.glob('*.h')):
        if path.name == skip:
            continue
        current = None
        for line in path.read_text().splitlines():
            m = re.match(r'#define (\w+_BASE) (0x[0-9a-fA-F]+)$', line)
            if m:
                bases[m[1]] = int(m[2], 16)
                base_headers.setdefault(m[1], path.name)
                continue
            m = re.match(r'#define (\w+) WIFI_MAC_REG\((?:(\w+_BASE) \+ )?(0x[0-9a-fA-F]+)\)$', line)
            if m:
                current = bases.get(m[2], 0) + int(m[3], 16) if not m[2] or m[2] in bases else None
                if current is not None:
                    registers.setdefault(current, (m[1], path.name))
                continue
            m = re.match(r'#define (\w+)_M (0x[0-9a-fA-F]+)$', line)
            if m and current is not None:
                fields.setdefault((current, int(m[2], 16)), (m[1], path.name))
            elif line.startswith('#define') and '_V ' not in line and '_S ' not in line:
                current = None
    return registers, fields, base_headers


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('object')
    parser.add_argument('--prefix', action='append', default=[], help='function name prefix to strip, repeatable')
    parser.add_argument('--block', action='append', required=True, help='NAME=0xBASE[:0xSIZE] of a register block')
    parser.add_argument('--register', action='append', default=[], help='0xADDR=NAME')
    parser.add_argument('--interrupts', default='', help='0xADDR,... of registers that share interrupt bits')
    parser.add_argument('--write', action='store_true')
    parser.add_argument('--show', action='append', default=[], help='print the first spelling of a function')
    args = parser.parse_args()
    library, name = args.object.split('/')
    original = ROOT / 'build' / 'orig' / library / f'{name}.o'
    blocks = []
    for text in args.block:
        block, _, span = text.partition('=')
        base, _, size = span.partition(':')
        blocks.append((block, int(base, 0), int(size, 0) if size else 0x1000))
    registers = {int(k, 0): v for k, v in (r.split('=') for r in args.register)}
    shared = [int(x, 0) for x in args.interrupts.split(',') if x]
    names = Names(blocks, registers, shared, *known_names(ROOT / 'include', f'{name}_reg.h'))
    theirs = match.functions(original)
    plans, analyses = [], {}
    for function, section, bind in functions_in_order(original):
        try:
            statements, result = classify(*evaluate(disassemble(library, original, function)))
            nargs = argument_count(statements, result)
            analyses[function] = (section, bind, statements, result, nargs)
            plans.append((function, list(spellings(function, section, bind, statements, result, names, args.prefix, nargs))))
        except Unsupported as error:
            plans.append((function, []))
            print(f'skip {function}: {error}', file=sys.stderr)
    for function, candidates in plans:
        if function in args.show and candidates:
            print(candidates[0])
    header = header_text(names)
    fresh = lambda: Names(blocks, registers, shared, *known_names(ROOT / 'include', f'{name}_reg.h'))
    kept = {}
    depth = max((len(c) for _, c in plans), default=0)
    trial_include = ROOT / 'build' / 'trial' / 'include'
    trial = ROOT / 'build' / 'trial' / library / f'{name}.c'
    trial_include.mkdir(parents=True, exist_ok=True)
    trial.parent.mkdir(parents=True, exist_ok=True)
    (trial_include / f'{name}_reg.h').write_text(header)
    os.environ['MATCH_EXTRA_CFLAGS'] = (os.environ.get('MATCH_EXTRA_CFLAGS', '') + f' -I{trial_include}').strip()
    for attempt in range(depth):
        pending = [(f, c[attempt]) for f, c in plans if f not in kept and attempt < len(c)]
        if not pending:
            break
        defined = {f for f, _ in plans}
        externs = [f'extern void {c}();' for c in sorted(names.calls - defined)]
        source = ['#include <stdint.h>', '', f'#include "{name}_reg.h"', ''] + externs + [''] + [t for _, t in pending]
        trial.write_text('\n'.join(source))
        ours = match.functions(match.compile_source(trial))
        for function, text in pending:
            if ours.get(function) is not None and ours.get(function) == theirs.get(function):
                kept[function] = attempt
    for function, candidates in plans:
        status = 'MATCH' if function in kept else ('differ' if candidates else 'skipped')
        print(f'{status:8} {function}')
    print(f'{library}/{name}: {len(kept)} of {len(plans)} functions match', file=sys.stderr)
    if not args.write:
        return
    target = ROOT / 'src' / library / f'{name}.c'
    header_path = ROOT / 'include' / f'{name}_reg.h'
    if target.exists() or header_path.exists():
        raise SystemExit(f'{target} or {header_path} exists; not overwriting')
    names = fresh()
    texts = {}
    for function, _ in plans:
        if function in kept:
            section, bind, statements, result, nargs = analyses[function]
            texts[function] = list(spellings(function, section, bind, statements, result, names, args.prefix,
                                             nargs))[kept[function]]
    header_path.write_text(header_text(names))
    defined = {f for f, _ in plans}
    body = ['#include <stdint.h>', '', f'#include "{name}_reg.h"', '']
    body += [f'extern void {c}();' for c in sorted(names.calls - defined)] + ['']
    body += [texts[f] for f, _ in plans if f in kept]
    target.write_text('\n'.join(body))


if __name__ == '__main__':
    main()
