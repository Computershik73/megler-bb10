#!/usr/bin/env python3
"""Adds up a trace of ART's own sampling (megler-art.trace, the flag art-trace-<from>-<to>, core/src/artvm/mg_artvm.c).

  art-trace.py <file> threads                         the threads by the time their stacks changed or ran, and what each did most
  art-trace.py <file> line <step ms> [thread]         a line for each step of time: what each busy thread was in (its app's own frame)
  art-trace.py <file> tree <thread> [from ms] [to ms] [least %]    a thread's calls as a tree, inclusive
  art-trace.py <file> flat <thread> [from ms] [to ms]  its methods by their own time

A thread is named by a part of its name or its number. A sample is a stack ART saw; the time to the next is its. Time is of the wall:
what waits is there too, under Object.wait, Unsafe.park and the like (left out of `threads`, as is what natives wait in).
"""
import collections
import struct
import sys

WAITS = ('java.lang.Object.wait', 'sun.misc.Unsafe.park', 'android.os.MessageQueue.nativePollOnce', 'java.lang.Thread.sleep', 'java.lang.Thread.parkFor$')


def load(path):
    d = open(path, 'rb').read()
    end = d.index(b'*end\n') + 5
    threads, methods, part = {}, {}, None
    for line in d[:end].decode('utf-8', 'replace').split('\n'):
        if line.startswith('*'):
            part = line
            continue
        f = line.split('\t')
        if part == '*threads' and len(f) == 2:
            threads[int(f[0])] = f[1]
        elif part == '*methods' and len(f) >= 3:
            methods[int(f[0], 16)] = f[1].replace('/', '.') + '.' + f[2]
    b = d[end:]
    magic, version, offset, start = struct.unpack_from('<IHHQ', b, 0)
    assert magic == 0x574F4C53, 'not a trace'
    size = struct.unpack_from('<H', b, 16)[0] if version >= 3 else 9
    dual = size >= 14
    rows = collections.defaultdict(list)          # thread: (ms, stack) as it changed
    stacks = collections.defaultdict(list)
    last = 0
    for at in range(offset, len(b) - size + 1, size):
        t, m = struct.unpack_from('<HI', b, at)
        wall = struct.unpack_from('<I', b, at + (10 if dual else 6))[0] / 1000.0
        s = stacks[t]
        if m & 3 == 0:
            s.append(m & ~3)
        elif s:
            if m & ~3 in s:
                while s and s.pop() != m & ~3:
                    pass
        if rows[t] and rows[t][-1][0] == wall:
            rows[t][-1] = (wall, tuple(s))
        else:
            rows[t].append((wall, tuple(s)))
        last = max(last, wall)
    return threads, methods, rows, last


def spans(rows, last, lo, hi):
    for i, (at, s) in enumerate(rows):
        to = rows[i + 1][0] if i + 1 < len(rows) else last
        a, z = max(at, lo), min(to, hi)
        if z > a and s:
            yield a, z, s


def main():
    threads, methods, rows, last = load(sys.argv[1])
    name = lambda m: methods.get(m, hex(m))
    what = sys.argv[2] if len(sys.argv) > 2 else 'threads'
    waits = lambda s: any(name(m).startswith(WAITS) for m in s[-3:])

    def pick(key):
        return [t for t in rows if str(t) == key or key.lower() in threads.get(t, '').lower()]
    if what == 'threads':
        out = []
        for t, r in rows.items():
            own = collections.Counter()
            for a, z, s in spans(r, last, 0, 1e12):
                if not waits(s):
                    own[name(s[-1])] += z - a
            out.append((sum(own.values()), t, own))
        for total, t, own in sorted(out, key=lambda x: -x[0])[:40]:
            if total < 5:
                break
            print('%7.0f ms  %3d %-34s %s' % (total, t, threads.get(t, '?')[:34], ', '.join('%s %.0f' % x for x in own.most_common(5))))
    elif what == 'line':
        step = float(sys.argv[3])
        only = pick(sys.argv[4]) if len(sys.argv) > 4 else list(rows)
        at = 0.0
        while at < last:
            busy = []
            for t in only:
                c = collections.Counter()
                for a, z, s in spans(rows[t], last, at, at + step):
                    if not waits(s):
                        c[name(s[-1])] += z - a
                if c:
                    busy.append((sum(c.values()), t, c))
            busy.sort(key=lambda x: -x[0])
            print('%6.0f ms: %s' % (at, ' | '.join('%d %s %.0f%% %s' % (t, threads.get(t, '?')[:14], 100 * n / step, c.most_common(1)[0][0]) for n, t, c in busy[:6])))
            at += step
    else:
        lo = float(sys.argv[4]) if len(sys.argv) > 4 else 0
        hi = float(sys.argv[5]) if len(sys.argv) > 5 else 1e12
        least = float(sys.argv[6]) if len(sys.argv) > 6 else 2
        for t in pick(sys.argv[3]):
            total = 0
            own, tree = collections.Counter(), {}
            for a, z, s in spans(rows[t], last, lo, hi):
                total += z - a
                own[name(s[-1])] += z - a
                node = tree
                for m in s:
                    e = node.setdefault(m, [0, {}])
                    e[0] += z - a
                    node = e[1]
            if not total:
                continue
            print('== %d %s: %.0f ms' % (t, threads.get(t, '?'), total))
            if what == 'flat':
                for m, n in own.most_common(40):
                    print('  %6.0f ms %5.1f%%  %s' % (n, 100 * n / total, m))
                continue

            def walk(node, depth):
                for m, (n, kids) in sorted(node.items(), key=lambda x: -x[1][0]):
                    if 100 * n / total < least:
                        continue
                    print('  %5.1f%% %6.0f %s%s' % (100 * n / total, n, '  ' * depth, name(m)))
                    walk(kids, depth + 1)
            walk(tree, 0)


main()
