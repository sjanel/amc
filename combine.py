#!/usr/bin/env python3
"""combine.py <run directory>...: one directory per machine (its results/ holds <round>.<version>.<type>.txt).
One value per block of 3 rounds, in which each version had each place: the median of the time against 'off' in the same round. Then the
median of the blocks of all the machines and its interval at 95 % or more (order statistics: no assumption on the noise). The error is what 'control' shows, whose code is the
same for equal, eraseif and merge, with 'on' at 65 536 groups, where both look ahead. An effect is kept (*) if its interval excludes 0,
it exceeds that error, and each machine alone gives the same sign."""
import collections, glob, math, os, statistics as st, sys
def interval(x):
    x = sorted(x); n = len(x); k = 0; p = 0.0  # drop k values on each side while the coverage stays >= 95 %
    while k < (n - 1) // 2:
        p += math.comb(n, k) / 2 ** n
        if 1 - 2 * p < 0.95: break
        k += 1
    return (x[max(k - 1, 0)], x[n - 1 - max(k - 1, 0)]) if n >= 6 else (x[0], x[-1])
V = collections.defaultdict(list); ONE = collections.defaultdict(list); NS = collections.defaultdict(list); CHK = collections.defaultdict(set)
DIRS = [d for d in sys.argv[1:] if glob.glob(os.path.join(d, 'results', '*.txt'))]
for d in DIRS:
    R = collections.defaultdict(dict)
    for f in glob.glob(os.path.join(d, 'results', '*.txt')):
        r, v, t = os.path.basename(f)[:-4].split('.')
        for l in open(f):
            op, ty, n, mode, slots, ns, chk = l.split(); k = (op, ty, mode, int(n), int(slots) // 12)
            R[(k, v)][r] = float(ns); CHK[(k, r)].add(chk)
    for k in {k for k, v in R if v == 'off'}:
        NS[k].append(st.median(R[(k, 'off')].values()))
        for v in ('control', 'on'):
            q = [R[(k, v)][r] / R[(k, 'off')][r] - 1 for r in sorted(R[(k, 'off')], key=int) if r in R[(k, v)]]
            V[(k, v)] += [st.median(q[i:i + 3]) for i in range(0, len(q) - 2, 3)]
            ONE[(k, v)].append(st.median(q))
OPS, TY = ['equal', 'eraseif', 'merge', 'range'], ['u32', 'u64', 'string', 'flat32']
keys = sorted(NS, key=lambda k: (OPS.index(k[0]), TY.index(k[1]), k[2] == 'cold', k[3]))
def error(mode):
    same = [abs(st.median(V[(k, v)])) for k in keys for v in ('control', 'on') if k[2] == mode and k[0] != 'range' and (v == 'control' or k[4] >= 65536)]
    return sorted(same)[math.ceil(0.95 * len(same)) - 1] if same else 0.0
err = {m: error(m) for m in ('hot', 'cold')}
print(f"{len(DIRS)} machine(s); error, from 95 % of the comparisons of identical code: hot {100 * err['hot']:.1f} %, cold {100 * err['cold']:.1f} %\n")
f = lambda x: f"{100 * st.median(x):+6.1f}% [{100 * interval(x)[0]:+4.0f}..{100 * interval(x)[1]:+4.0f}]"
print(f"{'op':8}{'type':8}{'mode':6}{'size':>7}{'groups':>7}{'off, ns':>9}   control               look-ahead on")
for k in keys:
    on = V[(k, 'on')]; lo, hi = interval(on); m = st.median(on)
    star = ' *' if (lo > 0 or hi < 0) and len({x > 0 for x in ONE[(k, 'on')]}) == 1 and abs(m) > err[k[2]] and not (k[0] == 'range' or k[4] >= 65536) else ''
    print(f"{k[0]:8}{k[1]:8}{k[2]:6}{k[3]:7}{k[4]:7}{st.median(NS[k]):9.2f}   {f(V[(k, 'control')])}   {f(on)}{star}")
print('\nLook-ahead on against off, geometric mean of the sizes with the same number of groups:')
gm = lambda x: math.exp(sum(map(math.log, x)) / len(x)) - 1
for op in OPS[:3]:
    for ty in TY[:3]:
        for mode in ('hot', 'cold'):
            c = [(g, [1 + st.median(V[(k, 'on')]) for k in keys if k[:3] == (op, ty, mode) and k[4] == g]) for g in (4096, 8192, 16384, 32768, 65536)]
            if any(x for g, x in c): print(f"  {op:8}{ty:7}{mode:5}" + ''.join(f"  2^{int(math.log2(g))} {100 * gm(x):+6.1f}%" for g, x in c if x))
bad = {k[0] for k, s in CHK.items() if len(s) != 1}
if bad: print('\nWARNING, the versions do not give the same results:', sorted(bad)[:5])
