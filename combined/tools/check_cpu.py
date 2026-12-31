#!/usr/bin/env python3
"""Stops a release whose programs need more than the first 64-bit PCs had (SSE2): no SSE3 .. AVX-512, no BMI, FMA, POPCNT.
   check_cpu.py FILES...   needs objdump (llvm-objdump for a Mac's). For Apple silicon nothing is checked: its first chip is the least there is."""
import re, subprocess, sys
NEW = re.compile(r'^(v[a-z0-9]+|k(mov|and|or|xor|not|test|unpck|shift|add)[a-z]*|(andn|bextr|bls[a-z]+|bzhi|mulx|pdep|pext|rorx|sarx|shlx|shrx|lzcnt|tzcnt|popcnt|movbe|crc32)[lqwb]?|'
                 r'(addsub|hadd|hsub|movddup|movshdup|movsldup|lddqu)[a-z]*|p(abs|align|hadd|hsub|maddubs|mulhrs|shufb|sign|blend|cmpeqq|cmpgtq|cmp[ei]str|ext?r[bdq]|insr[bdq]|max(sb|sd|ud|uw)|min(sb|sd|ud|uw)|mov[sz]x|muldq|mulld|test|ackusdw|hminpos)[a-z]*|'
                 r'(round|blend|dpp|extractps|insertps|movntdqa|mpsadbw|aes|pclmul|sha[12])[a-z0-9]*)$')
OK = {'verr', 'verw', 'tzcnt'}      # tzcnt: 'rep bsf', which older processors run as bsf; compilers write it for them on purpose
bad = 0
for f in sys.argv[1:]:
    head = open(f, 'rb').read(4); mac = head in (b'\xcf\xfa\xed\xfe', b'\xca\xfe\xba\xbe')
    tool = [sorted(__import__('glob').glob('/usr/bin/llvm-objdump*'))[0], '--arch=x86_64', '-d', '--no-show-raw-insn'] if mac else ['objdump', '-d', '--no-show-raw-insn']
    n, seen = 0, {}
    p = subprocess.Popen(tool + [f], stdout=subprocess.PIPE, text=True, errors='replace')
    for l in p.stdout:
        a = l.split(':', 1)
        if len(a) < 2: continue
        w = a[1].split()
        if not w: continue
        if w[0] in ('rep', 'repz', 'repnz', 'lock', 'bnd', 'notrack', 'data16') and len(w) > 1: w = w[1:]
        n += 1
        if NEW.match(w[0]) and w[0] not in OK: seen.setdefault(w[0], l.strip())
    if n < 500 and not mac: seen['?'] = 'nothing was read'
    print('%-60s %8d instructions  %s' % (f[-60:], n, 'fine' if not seen else 'TOO NEW: ' + ', '.join(sorted(seen)[:12])))
    if seen: bad = 1; print('    ' + '\n    '.join(list(seen.values())[:3]))
sys.exit(bad)
