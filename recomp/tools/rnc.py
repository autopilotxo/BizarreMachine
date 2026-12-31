#!/usr/bin/env python3
"""RNC ProPack unpacker (methods 1 and 2), written for the Chaos Engine disk extraction.
Method 1 comes from tools/unpack_achaos.py; method 2 follows the ProPack format
(literal / 2-byte / 3-byte / long matches, 4-byte literal runs, byte-wise MSB-first bits)."""
import struct, sys
sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
import unpack_achaos as U

def header(buf, p=0):
    if buf[p:p+3] != b'RNC' or buf[p+3] not in (1, 2): return None
    usize, psize, ucrc, pcrc = struct.unpack_from('>IIHH', buf, p + 4)
    return buf[p+3], usize, psize, ucrc, pcrc

def rnc2(buf, p=0):
    m, usize, psize, ucrc, pcrc = header(buf, p)
    src = buf[p+18:p+18+psize]
    if U.crc16(src) != pcrc: raise ValueError('packed CRC')
    st = {'i': 0, 'bb': 0, 'bc': 0}
    def byte():
        b = src[st['i']]; st['i'] += 1; return b
    def bits(n):
        v = 0
        for _ in range(n):
            if not st['bc']: st['bb'] = byte(); st['bc'] = 8
            v = v << 1 | (st['bb'] >> 7 & 1); st['bb'] = st['bb'] << 1 & 0xff; st['bc'] -= 1
        return v
    def moff():
        o = 0
        if bits(1):
            o = bits(1)
            if bits(1):
                o = ((o << 1) | bits(1)) | 4
                if not bits(1): o = (o << 1) | bits(1)
            elif not o:
                o = bits(1) + 2
        return ((o << 8) | byte()) + 1
    out = bytearray()
    bits(1); bits(1)                       # lock / key flags
    while len(out) < usize:
        while True:
            if not bits(1):
                out.append(byte()); continue
            if bits(1):
                if bits(1):
                    if bits(1):
                        cnt = byte() + 8
                        if cnt == 8: bits(1); break      # end of chunk
                    else:
                        cnt = 3
                    off = moff()
                else:
                    cnt = 2; off = byte() + 1
            else:
                cnt = bits(1) + 4
                if bits(1): cnt = ((cnt - 1) << 1) + bits(1)
                if cnt == 9:
                    n = (bits(4) << 2) + 12
                    for _ in range(n): out.append(byte())
                    continue
                off = moff()
            for _ in range(cnt): out.append(out[-off])
    out = bytes(out[:usize])
    if U.crc16(out) != ucrc: raise ValueError('unpacked CRC')
    return out

def unpack(buf, p=0):
    h = header(buf, p)
    if not h: raise ValueError('not RNC')
    if h[0] == 1:
        # the method-1 bit reader looks a few bytes ahead of the packed data
        img, _ = U.rnc1(bytes(buf[p:p + 18 + h[2]]) + bytes(8), 0)
        return bytes(img)
    return rnc2(buf, p)

if __name__ == '__main__':
    d = open(sys.argv[1], 'rb').read()
    open(sys.argv[2], 'wb').write(unpack(d, int(sys.argv[3], 0) if len(sys.argv) > 3 else 0))
