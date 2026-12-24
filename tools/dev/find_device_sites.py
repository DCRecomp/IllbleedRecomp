# SPDX-License-Identifier: MIT
"""Find the instructions of a boot image that can reach a device register, without running it.

The site tables (config/ib15_sites_*_us.tsv) began with the places seen in execution. A screen that
no recording opened yet has places of its own. This search follows the control flow from every
function and every literal with a device address, and keeps, per register, the few constants that
can be there. It reads the image only and prints addresses, no game data.

  find_device_sites.py IMAGE BASE TABLE           lists what the table does not have; exit 1 if any
  find_device_sites.py IMAGE BASE TABLE --add     adds those places to the table

An address the code computes from data (a handler table) cannot be found this way: the game still
serves and logs such an access (BootBus::contract).
"""
import argparse
from collections import Counter, defaultdict
from pathlib import Path
import struct
import sys

# Found by the search and left out on purpose, with the reason.
REVIEWED = [
    (0x8C011520, 0x8C011522, "a 16-bit store in the caller's variable; the address is not a register"),
    (0x8C12F900, 0x8C12FC00, "register dump of the SDK's crash screen"),
    (0x8C147F80, 0x8C148260, "development serial line, used only by that crash screen"),
]
P4 = [(0xFF000000, 0xFF000040), (0xFF200000, 0xFF200024), (0xFF800000, 0xFF800050), (0xFF900000, 0xFFA00044),
      (0xFFC00000, 0xFFC00014), (0xFFC80000, 0xFFC80040), (0xFFD00000, 0xFFD00010), (0xFFD80000, 0xFFD80030),
      (0xFFE00000, 0xFFE00024), (0xFFE80000, 0xFFE80028)]
AREA0 = [(0x005F6800, 0x005FA000), (0x00600000, 0x00600800), (0x00700000, 0x00708000), (0x00710000, 0x0071000C)]
# The same division as serviceOwns (system/bus/services.cpp), for the addresses above.
SERVICES = [
    (1, "timer", 0xFFD80000, 0xFFD80030), (2, "clock", 0x00710000, 0x0071000C), (3, "sound-control", 0x00702C00, 0x00702C04),
    (4, "system-info", 0x005F689C, 0x005F68A0), (4, "system-info", 0x00600000, 0x00600008),
    (5, "cable", 0xFF80002C, 0xFF800034), (6, "serial", 0xFFE80000, 0xFFE80100), (7, "interrupts", 0x005F6900, 0x005F6A00),
    (8, "bus-FIFO", 0x005F688C, 0x005F6890), (9, "list-DMA", 0x005F6800, 0x005F6824), (9, "list-DMA", 0xFFA00000, 0xFFA00044),
    (10, "G1", 0x005F7400, 0x005F7500), (11, "G2", 0x005F7800, 0x005F7900), (11, "G2", 0x00700000, 0x00708000),
    (12, "Maple", 0x005F6C00, 0x005F6D00), (13, "video-interface", 0x005F7C00, 0x005F7D00),
    (14, "video", 0x005F8000, 0x005FA000), (16, "interrupt-levels", 0xFFD00000, 0xFFD00010),
    (17, "system-bus", 0x005F6840, 0x005F6900), (20, "cache", 0xFF000000, 0xFF000048)]

LIMIT = 8           # constants kept per register
REVISITS = 40       # passes over one block
STACK = 0x70000000  # stand-in for the stack pointer at a function's entry
MASK = 0xFFFFFFFF
NONE = frozenset()


def physical(address):
    return address if address >= 0xE0000000 else address & 0x1FFFFFFF


def is_register(address):
    ranges = P4 if address >= 0xE0000000 else AREA0
    return any(low <= physical(address) < high for low, high in ranges)


def service_of(addresses):
    """The first service of the list that owns every address seen at a place."""
    owners = {}
    for i, name, low, high in SERVICES:
        owners.setdefault((i, name), set()).update(a for a in addresses if low <= physical(a) < high)
    return next((service for service, owned in owners.items() if owned == set(addresses)), None)


def signed(value, bits):
    return value - (1 << bits) if value >> (bits - 1) & 1 else value


def limited(values):
    values = frozenset(values)
    if len(values) <= LIMIT:
        return values
    return frozenset(sorted(values, key=lambda v: (not is_register(v), v))[:LIMIT])


class Search:
    def __init__(self, image, base):
        self.image, self.base, self.end = image, base, base + len(image)
        self.states, self.work, self.passes = {}, [], Counter()
        self.found = defaultdict(set)  # instruction address: registers it can reach

    def word(self, address):
        return struct.unpack_from("<H", self.image, address - self.base)[0]

    def constant(self, address, size):
        if (address & 0x1FFFFFFF) >> 26 == 3:
            address = (address & 0x1FFFFFFF) | 0x8C000000
        if self.base <= address and address + size <= self.end:
            return int.from_bytes(self.image[address - self.base:address - self.base + size], "little")
        return None

    def is_code(self, address):
        return self.base <= address < self.end - 1 and not address & 1

    def reach(self, address, state):
        if not self.is_code(address):
            return
        old = self.states.get(address)
        if old is None:
            self.states[address] = dict(state)
            self.work.append(address)
            return
        changed = False
        for key, values in state.items():
            kept = old.get(key, NONE)
            if len(kept) >= LIMIT or values <= kept:
                continue
            old[key] = kept | frozenset(sorted(values - kept)[:LIMIT - len(kept)])
            changed = True
        if changed and self.passes[address] < REVISITS:
            self.passes[address] += 1
            self.work.append(address)

    def call(self, target, state):
        entry = {r: state.get(r, NONE) for r in (4, 5, 6, 7)}
        entry[15] = frozenset([STACK])
        self.reach((target & 0x1FFFFFFF) | 0x8C000000, entry)

    # One access; returns the constants a load can give.
    def access(self, pc, state, bases, offset, size, writing):
        result = set()
        for base in bases:
            address = (base + offset) & MASK
            if is_register(address):
                self.found[pc].add(address)
            if writing:
                continue
            if abs(address - STACK) < 0x100000:
                result |= state.get(("stack", address), NONE)
            else:
                value = self.constant(address, size)
                if value is not None:
                    result.add(signed(value, size * 8) & MASK)
        return limited(result)

    def store(self, pc, state, register, offset, value, size):
        bases = state.get(register, NONE)
        self.access(pc, state, bases, offset, size, True)
        if len(bases) == 1:
            address = (next(iter(bases)) + offset) & MASK
            if abs(address - STACK) < 0x100000:
                state["stack", address] = value

    def step(self, pc, state):
        w = self.word(pc)
        op, n, m, d, low = w >> 12, w >> 8 & 15, w >> 4 & 15, w & 15, w & 255
        reg = lambda r: state.get(r, NONE)
        moved = lambda values, delta: limited((v + delta) & MASK for v in values)
        each = lambda f, values: limited(f(v) & MASK for v in values)
        if op == 0xD:    # mov.l @(disp,pc),rn
            value = self.constant((pc & ~3) + 4 + low * 4, 4)
            state[n] = NONE if value is None else frozenset([value])
        elif op == 0x9:  # mov.w @(disp,pc),rn
            value = self.constant(pc + 4 + low * 2, 2)
            state[n] = NONE if value is None else frozenset([signed(value, 16) & MASK])
        elif op == 0xE:
            state[n] = frozenset([signed(low, 8) & MASK])
        elif op == 0x7:
            state[n] = moved(reg(n), signed(low, 8))
        elif op == 0x1:
            self.store(pc, state, n, d * 4, reg(m), 4)
        elif op == 0x5:
            state[n] = self.access(pc, state, reg(m), d * 4, 4, False)
        elif op == 0x2:
            if d < 3:
                self.store(pc, state, n, 0, reg(m), 1 << d)
            elif 4 <= d <= 6:
                value = reg(m)
                state[n] = moved(reg(n), -(1 << (d - 4)))
                self.store(pc, state, n, 0, value, 1 << (d - 4))
            elif d in (9, 10, 11):
                f = {9: lambda x, y: x & y, 10: lambda x, y: x ^ y, 11: lambda x, y: x | y}[d]
                state[n] = limited(f(x, y) for x in reg(n) for y in reg(m))
        elif op == 0x6:
            if d <= 2:
                state[n] = self.access(pc, state, reg(m), 0, 1 << d, False)
            elif 4 <= d <= 6:
                value = self.access(pc, state, reg(m), 0, 1 << (d - 4), False)
                state[m] = moved(reg(m), 1 << (d - 4))
                state[n] = value
            else:
                f = {3: lambda x: x, 7: lambda x: ~x, 8: lambda x: x & 0xFFFF0000 | x >> 8 & 255 | (x & 255) << 8,
                     9: lambda x: x >> 16 | x << 16, 11: lambda x: -x, 12: lambda x: x & 255, 13: lambda x: x & 65535,
                     14: lambda x: signed(x & 255, 8), 15: lambda x: signed(x & 65535, 16)}.get(d)
                state[n] = each(f, reg(m)) if f else NONE
        elif op == 0x3:
            if d in (8, 12):
                left, right, sign = reg(n), reg(m), 1 if d == 12 else -1
                if left and right:
                    state[n] = limited((x + sign * y) & MASK for x in left for y in right)
                else:  # a register plus an index nobody knows: the base still says which device it is
                    state[n] = limited(x for x in (left | right if d == 12 else NONE) if is_register(x))
            elif d in (10, 11, 14, 15):
                state[n] = NONE
        elif op == 0x4:
            left = {0x00: 1, 0x20: 1, 0x08: 2, 0x18: 8, 0x28: 16}.get(low)
            right = {0x01: 1, 0x09: 2, 0x19: 8, 0x29: 16}.get(low)
            if left:
                state[n] = each(lambda x: x << left, reg(n))
            elif right:
                state[n] = each(lambda x: x >> right, reg(n))
            elif d in (2, 3):   # sts.l / stc.l @-rn
                state[n] = moved(reg(n), -4)
                self.store(pc, state, n, 0, NONE, 4)
            elif d in (6, 7):   # lds.l / ldc.l @rm+
                self.access(pc, state, reg(n), 0, 4, False)
                state[n] = moved(reg(n), 4)
            elif d in (12, 13) or low in (0x04, 0x05, 0x10, 0x21, 0x24, 0x25):
                state[n] = NONE
        elif op == 0x8:
            if n in (0, 1):
                self.store(pc, state, m, d << n, reg(0), 1 << n)
            elif n in (4, 5):
                state[0] = self.access(pc, state, reg(m), d << (n - 4), 1 << (n - 4), False)
        elif op == 0xC:
            if n == 7:
                state[0] = frozenset([(pc & ~3) + 4 + low * 4])
            elif n in (9, 10, 11):
                state[0] = each({9: lambda x: x & low, 10: lambda x: x ^ low, 11: lambda x: x | low}[n], reg(0))
        elif op == 0x0:
            if d in (4, 5, 6, 12, 13, 14):  # @(r0,rn)
                writing = d < 8
                index, bases = reg(0), reg(n if writing else m)
                both = {(x + y) & MASK for x in index for y in bases} if index and bases else \
                    {x for x in index | bases if is_register(x)}
                value = self.access(pc, state, both, 0, 1 << (d & 3), writing)
                if not writing:
                    state[n] = value
            elif d in (2, 10) or low == 0x29:
                state[n] = NONE

    def block(self, pc):
        state = dict(self.states[pc])
        delay = lambda: self.is_code(pc + 2) and self.step(pc + 2, state)
        while self.is_code(pc):
            w = self.word(pc)
            op, n, kind = w >> 12, w >> 8 & 15, w & 0xF0FF
            if op in (10, 11):  # bra, bsr
                target = pc + 4 + signed(w & 0xFFF, 12) * 2
                delay()
                if op == 10:
                    self.reach(target, state)
                    return
                self.call(target, state)
            elif w >> 8 in (0x89, 0x8B, 0x8D, 0x8F):  # bt, bf, bt/s, bf/s
                slot = w >> 8 >= 0x8D
                if slot:
                    delay()
                self.reach(pc + 4 + signed(w & 255, 8) * 2, state)
                self.reach(pc + (4 if slot else 2), state)
                return
            elif w in (0x000B, 0x002B):  # rts, rte
                delay()
                return
            elif kind in (0x400B, 0x402B, 0x0003, 0x0023):  # jsr, jmp, bsrf, braf
                targets = state.get(n, NONE)
                delay()
                if kind == 0x0023:
                    return
                if kind == 0x402B:
                    for target in targets:
                        self.reach(target, state)
                    return
                for target in targets:
                    self.call(target + (pc + 4 if kind == 0x0003 else 0), state)
            else:
                self.step(pc, state)
                pc += 2
                if pc in self.states:
                    self.reach(pc, state)
                    return
                continue
            for r in range(8):  # after a call only r8 to r15 keep their values
                state[r] = NONE
            self.reach(pc + 4, state)
            return

    def drain(self):
        while self.work:
            self.block(self.work.pop())

    def starts_function(self, address):
        w = self.word(address)
        return w & 0xFF0F == 0x2F06 or w == 0x4F22

    def run(self):
        for offset in range(0, len(self.image) - 3, 4):
            pointer = struct.unpack_from("<I", self.image, offset)[0]
            if self.is_code(pointer) and (self.starts_function(pointer) or self.word(pointer) >> 12 in (5, 6, 9, 13, 14)):
                self.call(pointer, {})
        for address in range(self.base, self.end - 6, 2):
            if self.word(address) == 0x000B and self.starts_function(address + 4):
                self.call(address + 4, {})
        self.call(self.base, {})
        self.drain()
        for address in range(self.base, self.end - 1, 2):  # code only reached through data
            w = self.word(address)
            if w >> 12 == 0xD and address not in self.states:
                value = self.constant((address & ~3) + 4 + (w & 255) * 4, 4)
                if value is not None and is_register(value):
                    self.reach(address, {15: frozenset([STACK])})
        self.drain()
        return self.found


def reviewed(address):
    return any(low <= address < high for low, high, _ in REVIEWED)


def main():
    parser = argparse.ArgumentParser(description="Device accesses of a boot image that a site table does not have.")
    parser.add_argument("image", type=Path)
    parser.add_argument("base", type=lambda text: int(text, 16))
    parser.add_argument("table", type=Path)
    parser.add_argument("--add", action="store_true")
    options = parser.parse_args()
    lines = options.table.read_text(encoding="ascii").splitlines()
    head = [line for line in lines if line.startswith("#")]
    rows = {int(line.split()[0], 16): line for line in lines if line and not line.startswith("#")}
    found = Search(options.image.read_bytes(), options.base).run()
    missing = {a: sorted(seen) for a, seen in sorted(found.items()) if a not in rows and not reviewed(a)}
    print(f"{len(found)} places found, {sum(a in found for a in rows)} of the {len(rows)} in the table, "
          f"{sum(map(reviewed, found))} left out on purpose, {len(missing)} missing")
    status = 0
    for address, seen in missing.items():
        service = service_of(seen)
        text = " ".join(f"{a:08x}" for a in seen[:4])
        if service is None:
            print(f"{address:08x} no single service: {text}")
            status = 1
            continue
        row = f"{address:08x} {service[0]} {service[1]}  # {text} (static)"
        print(row)
        rows[address] = row
        status = status or (0 if options.add else 1)
    if options.add and missing:
        options.table.write_text("\n".join(head + [rows[a] for a in sorted(rows)]) + "\n", encoding="ascii", newline="\n")
    return status


if __name__ == "__main__":
    sys.exit(main())
