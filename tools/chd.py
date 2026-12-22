#!/usr/bin/env python3
"""Read a compressed disc image (.chd) with the standard library only, for tools/sa_disc.py.

The game and the launcher use src/disc/chd_reader.cpp (libchdr); this reads the same files: version 5, DVD type (chdman createdvd)
and CD type (createcd, its 2048 data bytes per sector), packed with zlib, LZMA, Huffman, FLAC or Zstandard. A file that only holds
the changes to another one (a "parent") is refused. It is for the few files the build takes from the disc, not for speed.

    ChdFile(open(path, "rb")).read(offset, size)     the disc's own bytes
"""
import array
import importlib
import io
import struct
import zlib

MAGIC = b"MComprHD"
CD_SECTOR, CD_FRAME = 2352, 2448  # a raw sector; with its subchannels
DATA = 2048


class ChdError(ValueError):
    pass


def is_chd(f):
    """Does the open file start like a .chd? (the position is put back)"""
    at = f.tell()
    f.seek(0)
    head = f.read(8)
    f.seek(at)
    return head == MAGIC


class Bits:
    """Bits of a byte string, the highest of each byte first; zeros after its end."""

    def __init__(self, data, at=0):
        self.data, self.at = data, at

    def peek(self, n):
        first, last = self.at >> 3, (self.at + n + 7) >> 3
        part = self.data[first:last]
        v = int.from_bytes(part, "big") << 8 * (last - first - len(part))
        return v >> (last * 8 - self.at - n) & ((1 << n) - 1)

    def get(self, n):
        v = self.peek(n)
        self.at += n
        return v

    def signed(self, n):
        v = self.get(n)
        return v - (1 << n) if n and v >> (n - 1) else v

    def zeros(self):
        """How many zeros come before the next 1; the 1 is taken too."""
        n = 0
        while True:
            v = self.peek(32)
            if v:
                skip = 32 - v.bit_length()
                self.at += skip + 1
                return n + skip
            if self.at >= len(self.data) * 8:
                raise ChdError("damaged sound data")
            n += 32
            self.at += 32


# ---- Huffman, the format's own (the list of blocks; the codec "huff") ---------------------------------------------------------------

def _huffman_table(lengths, maxbits):
    """[(symbol, length)] for every value of the next `maxbits` bits."""
    count = [0] * (maxbits + 1)
    for n in lengths:
        if n > maxbits:
            raise ChdError("damaged (a code that is too long)")
        count[n] += 1
    start, code = [0] * (maxbits + 1), 0
    for n in range(maxbits, 0, -1):
        start[n] = code
        code = (code + count[n]) >> 1
    table = [(0, 1)] * (1 << maxbits)
    for symbol, n in enumerate(lengths):
        if n:
            first = start[n] << (maxbits - n)
            start[n] += 1
            if first + (1 << (maxbits - n)) > len(table):
                raise ChdError("damaged (codes that do not fit)")
            table[first:first + (1 << (maxbits - n))] = [(symbol, n)] * (1 << (maxbits - n))
    return table


def _symbol(table, maxbits, bits):
    symbol, n = table[bits.peek(maxbits)]
    bits.at += n
    return symbol


def _huff(src, size):
    bits = Bits(src)
    small = [0] * 24
    small[0] = bits.get(3)
    first, n = bits.get(3) + 1, 0
    for i in range(first, 24):
        if n == 7:
            break
        n = bits.get(3)
        small[i] = 0 if n == 7 else n
    table = _huffman_table(small, 6)
    lengths, last = [], 0
    while len(lengths) < 256:
        v = _symbol(table, 6, bits)
        if v:
            last = v - 1
            lengths.append(last)
        else:
            n = bits.get(3) + 2
            if n == 9:
                n += bits.get(8)
            lengths += [last] * n
    table = _huffman_table(lengths[:256], 16)
    return bytes(_symbol(table, 16, bits) for _ in range(size))


# ---- FLAC: 16 bit stereo frames without the file's header ---------------------------------------------------------------------------

def _flac_residual(bits, size, order, out):
    method, parts = bits.get(2), bits.get(4)
    width = 4 + method
    if method > 1:
        raise ChdError("damaged sound data")
    for part in range(1 << parts):
        rice = bits.get(width)
        n = (size >> parts) - (0 if part else order)
        if rice == (1 << width) - 1:
            raw = bits.get(5)
            out.extend(bits.signed(raw) for _ in range(n))
            continue
        for _ in range(n):
            v = bits.zeros() << rice | bits.get(rice)
            out.append(v >> 1 ^ -(v & 1))


_FLAC_FIXED = ((), (1,), (2, -1), (3, -3, 1), (4, -6, 4, -1))


def _flac_channel(bits, size, depth):
    if bits.get(1):
        raise ChdError("damaged sound data")
    kind = bits.get(6)
    wasted = bits.zeros() + 1 if bits.get(1) else 0
    depth -= wasted
    if kind == 0:
        out = [bits.signed(depth)] * size
    elif kind == 1:
        out = [bits.signed(depth) for _ in range(size)]
    else:
        if 8 <= kind <= 12:
            order = kind - 8
        elif kind >= 32:
            order = kind - 31
        else:
            raise ChdError("damaged sound data")
        out = [bits.signed(depth) for _ in range(order)]
        shift, weights = 0, _FLAC_FIXED[order] if kind < 32 else ()
        if kind >= 32:
            precision, shift = bits.get(4) + 1, bits.signed(5)
            weights = [bits.signed(precision) for _ in range(order)]
        rest = []
        _flac_residual(bits, size, order, rest)
        for r in rest:
            at = len(out)
            out.append(r + (sum(w * out[at - 1 - i] for i, w in enumerate(weights)) >> shift))
    return [v << wasted for v in out] if wasted else out


def _flac(src, size, order):
    """`size` bytes of samples, each written in byte order "<" or ">"."""
    bits = Bits(src)
    left, right = [], []
    while len(left) * 4 < size:
        if bits.get(14) != 0x3FFE:
            raise ChdError("damaged sound data")
        bits.get(2)
        block, rate, mode, depth = bits.get(4), bits.get(4), bits.get(4), bits.get(3)
        bits.get(1)
        lead = bits.get(8)  # the frame's number, as UTF-8 writes one
        while lead & 0xC0 == 0xC0:
            bits.get(8)
            lead = lead << 1 & 0xFF
        n = (0, 192, 576, 1152, 2304, 4608)[block] if block < 6 else bits.get(8) + 1 if block == 6 else bits.get(16) + 1 if block == 7 else 256 << (block - 8)
        bits.get({12: 8, 13: 16, 14: 16}.get(rate, 0))
        bits.get(8)
        if mode not in (1, 8, 9, 10) or depth not in (0, 4) or not n:
            raise ChdError("damaged sound data")
        a = _flac_channel(bits, n, 17 if mode == 9 else 16)
        b = _flac_channel(bits, n, 17 if mode in (8, 10) else 16)
        if mode == 8:    # left, left - right
            b = [x - y for x, y in zip(a, b)]
        elif mode == 9:  # left - right, right
            a = [x + y for x, y in zip(a, b)]
        elif mode == 10:  # the middle, left - right
            mid = [(x << 1) | (y & 1) for x, y in zip(a, b)]
            a, b = [(x + y) >> 1 for x, y in zip(mid, b)], [(x - y) >> 1 for x, y in zip(mid, b)]
        left += a
        right += b
        bits.at = (bits.at + 7 & ~7) + 16
    samples = [0] * (2 * len(left))
    samples[0::2], samples[1::2] = left, right
    return struct.pack("%s%dh" % (order, size // 2), *samples[:size // 2])


# ---- Zstandard (RFC 8878), for a Python before 3.14 ---------------------------------------------------------------------------------

class _Back:
    """Bits read from the end of a byte string to its start (zstd's streams)."""

    def __init__(self, data):
        self.v = int.from_bytes(data, "little")
        if not data or not data[-1]:
            raise ChdError("damaged (zstd)")
        self.at = self.v.bit_length() - 1

    def peek(self, n):
        at = self.at - n
        return (self.v >> at if at >= 0 else self.v << -at) & ((1 << n) - 1)

    def get(self, n):
        v = self.peek(n)
        self.at -= n
        return v


def _fse_read(data, at, max_log):
    """The probabilities at `at`: (list, log, the place after them)."""
    v = int.from_bytes(data[at:at + 512], "little")
    log, pos = (v & 15) + 5, 4
    if log > max_log:
        raise ChdError("damaged (zstd)")
    left, limit, n = (1 << log) + 1, 1 << log, log + 1
    out = []
    while left > 1 and len(out) < 256:
        room = 2 * limit - 1 - left
        low = v >> pos & (limit - 1)
        if low < room:
            count, pos = low, pos + n - 1
        else:
            count, pos = v >> pos & (2 * limit - 1), pos + n
            if count >= limit:
                count -= room
        count -= 1
        left -= abs(count)
        out.append(count)
        if count == 0:
            while True:
                more = v >> pos & 3
                pos += 2
                out += [0] * more
                if more != 3:
                    break
        while left < limit:
            n, limit = n - 1, limit >> 1
    if left != 1:
        raise ChdError("damaged (zstd)")
    return out, log, at + (pos + 7) // 8


def _fse_table(probs, log):
    """For each state: (symbol, bits to read, what they are added to)."""
    size = 1 << log
    symbols, high, follow = [0] * size, size - 1, [max(1, p) if p else 0 for p in probs]
    for s, p in enumerate(probs):
        if p == -1:
            symbols[high] = s
            high -= 1
    step, pos = (size >> 1) + (size >> 3) + 3, 0
    for s, p in enumerate(probs):
        for _ in range(max(0, p)):
            symbols[pos] = s
            pos = (pos + step) & (size - 1)
            while pos > high:
                pos = (pos + step) & (size - 1)
    table = []
    for s in symbols:
        n = follow[s]
        follow[s] += 1
        bits = log - n.bit_length() + 1
        table.append((s, bits, (n << bits) - size))
    return table


_LL = [(i, 0) for i in range(16)] + [(16, 1), (18, 1), (20, 1), (22, 1), (24, 2), (28, 2), (32, 3), (40, 3), (48, 4), (64, 6)] + [(1 << n, n) for n in range(7, 17)]
_ML = [(i + 3, 0) for i in range(32)] + [(35, 1), (37, 1), (39, 1), (41, 1), (43, 2), (47, 2), (51, 3), (59, 3), (67, 4), (83, 4), (99, 5)] + \
      [((1 << n) + 3, n) for n in range(7, 17)]
_FSE_KINDS = (  # literal lengths, offsets, match lengths: the most bits, the usual table
    (9, ([4, 3] + [2] * 11 + [1] * 3 + [2] * 9 + [3, 2] + [1] * 5 + [-1] * 4, 6)),
    (8, ([1] * 6 + [2] * 3 + [1] * 15 + [-1] * 5, 5)),
    (9, ([1, 4, 3] + [2] * 6 + [1] * 37 + [-1] * 7, 6)),
)


class _Zstd:
    def __init__(self):
        self.huffman, self.tables, self.repeat, self.out = None, [None] * 3, [1, 4, 8], bytearray()

    def frame(self, src):
        if src[:4] != b"\x28\xb5\x2f\xfd":
            raise ChdError("damaged (zstd)")
        flags = src[4]
        single = flags >> 5 & 1
        at = 5 + (not single) + (0, 1, 2, 4)[flags & 3] + (single, 2, 4, 8)[flags >> 6]
        last = 0
        while not last:
            head = int.from_bytes(src[at:at + 3], "little")
            last, kind, size = head & 1, head >> 1 & 3, head >> 3
            at += 3
            if at >= len(src):
                raise ChdError("damaged (zstd)")
            if kind == 0:
                self.out += src[at:at + size]
            elif kind == 1:
                self.out += src[at:at + 1] * size
                size = 1
            elif kind == 2:
                self.block(src[at:at + size])
            else:
                raise ChdError("damaged (zstd)")
            at += size
        return bytes(self.out)

    def weights(self, data):
        """A Huffman table and the bytes it took."""
        n = data[0]
        if n >= 128:
            n -= 127
            used = 1 + (n + 1) // 2
            w = [b for x in data[1:used] for b in (x >> 4, x & 15)][:n]
        else:
            used = 1 + n
            probs, log, at = _fse_read(data[:used], 1, 6)
            table, bits, w = _fse_table(probs, log), _Back(data[at:used]), []
            states = [bits.get(log), bits.get(log)]
            while len(w) < 255:
                symbol, take, base = table[states[0]]
                w.append(symbol)
                value = bits.get(take)
                if bits.at < 0:
                    w.append(table[states[1]][0])
                    break
                states = [states[1], base + value]
        total = sum(1 << x - 1 for x in w if x)
        maxbits = total.bit_length()
        rest = (1 << maxbits) - total
        if not total or maxbits > 11 or rest & (rest - 1):
            raise ChdError("damaged (zstd)")
        w.append(rest.bit_length())
        table = []
        for weight in range(1, maxbits + 1):
            for symbol, x in enumerate(w):
                if x == weight:
                    table += [(symbol, maxbits + 1 - weight)] * (1 << weight - 1)
        return (table, maxbits), used

    def stream(self, data, n):
        (table, maxbits), bits = self.huffman, _Back(data)
        out = bytearray()
        for _ in range(n):
            symbol, took = table[bits.peek(maxbits)]
            bits.at -= took
            out.append(symbol)
        return out

    def literals(self, src):
        kind, form = src[0] & 3, src[0] >> 2 & 3
        if kind < 2:
            head = (1, 2, 1, 3)[form]
            n = int.from_bytes(src[:head], "little") >> (4 if form & 1 else 3)
            return (src[head:head + n], head + n) if kind == 0 else (src[head:head + 1] * n, head + 1)
        head, width = ((3, 10), (3, 10), (4, 14), (5, 18))[form]
        v = int.from_bytes(src[:head], "little") >> 4
        n, packed = v & ((1 << width) - 1), v >> width
        data = src[head:head + packed]
        if kind == 2:
            self.huffman, used = self.weights(data)
            data = data[used:]
        if not self.huffman:
            raise ChdError("damaged (zstd)")
        if form == 0:
            return self.stream(data, n), head + packed
        sizes, at, each, out = struct.unpack_from("<3H", data), 6, (n + 3) // 4, bytearray()
        for i in range(4):
            end = at + sizes[i] if i < 3 else len(data)
            out += self.stream(data[at:end], each if i < 3 else n - 3 * each)
            at = end
        return out, head + packed

    def block(self, src):
        lit, at = self.literals(src)
        count = src[at]
        at += 1
        if count >= 128:
            if count < 255:
                count, at = (count - 128 << 8) + src[at], at + 1
            else:
                count, at = src[at] + (src[at + 1] << 8) + 0x7F00, at + 2
        if not count:
            self.out += lit
            return
        modes = src[at]
        at += 1
        for i, shift in enumerate((6, 4, 2)):
            max_log, usual = _FSE_KINDS[i]
            mode = modes >> shift & 3
            if mode == 0:
                self.tables[i] = (_fse_table(*usual), usual[1])
            elif mode == 1:
                self.tables[i] = ([(src[at], 0, 0)], 0)
                at += 1
            elif mode == 2:
                probs, log, at = _fse_read(src, at, max_log)
                self.tables[i] = (_fse_table(probs, log), log)
            elif not self.tables[i]:
                raise ChdError("damaged (zstd)")
        (ll, ll_log), (of, of_log), (ml, ml_log) = self.tables
        bits = _Back(src[at:])
        a, b, c = bits.get(ll_log), bits.get(of_log), bits.get(ml_log)
        out, repeat, used = self.out, self.repeat, 0
        for i in range(count):
            offset = (1 << of[b][0]) + bits.get(of[b][0])
            base, extra = _ML[ml[c][0]]
            match = base + bits.get(extra)
            base, extra = _LL[ll[a][0]]
            n = base + bits.get(extra)
            if offset > 3:
                offset -= 3
                repeat[:] = [offset] + repeat[:2]
            else:
                which = offset - 1 + (n == 0)
                offset = repeat[which] if which < 3 else repeat[0] - 1
                if which:
                    repeat[:] = [offset] + ([repeat[0], repeat[2]] if which == 1 else repeat[:2])
            out += lit[used:used + n]
            used += n
            if not 0 < offset <= len(out):
                raise ChdError("damaged (zstd)")
            if offset >= match:
                at = len(out) - offset
                out += out[at:at + match]
            else:
                out += (out[-offset:] * (match // offset + 1))[:match]
            if i + 1 < count:
                a = ll[a][2] + bits.get(ll[a][1])
                c = ml[c][2] + bits.get(ml[c][1])
                b = of[b][2] + bits.get(of[b][1])
        out += lit[used:]


def _unzstd(src, size):
    try:
        out = importlib.import_module("compression.zstd").decompress(src)  # Python 3.14 and later
    except ImportError:
        out = _Zstd().frame(src)
    return out[:size]


def _lzma(src, size):
    import lzma
    # no end mark in the data: what comes after `size` bytes is not asked for
    d = lzma.LZMADecompressor(lzma.FORMAT_RAW, filters=[{"id": lzma.FILTER_LZMA1, "dict_size": max(size, 1 << 16), "lc": 3, "lp": 0, "pb": 2}])
    return d.decompress(src + bytes(16), size)


CODECS = {
    b"zlib": lambda src, size: zlib.decompress(src, -15),
    b"lzma": _lzma,
    b"huff": _huff,
    b"flac": lambda src, size: _flac(src[1:], size, "<" if src[:1] == b"L" else ">"),
    b"zstd": _unzstd,
    b"cdfl": lambda src, size: _flac(src, size, ">"),
}
CD_CODECS = {b"cdzl": CODECS[b"zlib"], b"cdlz": _lzma, b"cdzs": _unzstd}  # after a list of what was left out of each sector


class ChdFile:
    """The disc inside an open .chd. `size`: the disc's bytes."""

    def __init__(self, f):
        self.f = f
        f.seek(0, io.SEEK_END)
        end = f.tell()
        h = self._at(0, 124)
        if len(h) < 124 or h[:8] != MAGIC:
            raise ChdError("not a .chd")
        version = struct.unpack(">I", h[12:16])[0]
        if version != 5:
            raise ChdError("a .chd of an old or unknown version (%d); make it again with chdman" % version)
        if any(h[104:124]):
            raise ChdError("this .chd only holds the changes to another .chd")
        logical, self.map_at, _, self.hunk, self.unit = struct.unpack(">3Q2I", h[32:64])
        self.codecs = [h[i:i + 4] for i in range(16, 32, 4)]
        if not self.hunk or not self.unit:
            raise ChdError("damaged")
        self.count = (logical + self.hunk - 1) // self.hunk
        self.packed = any(self.codecs[0])
        if self.map_at == 0 or self.map_at + 16 > end:
            raise ChdError("this .chd is incomplete")
        self._map(end)
        self.last = (None, b"")
        self.frames, self.skip, self.size = 0, 0, logical
        if self.unit == CD_FRAME:
            self.frames = self.hunk // CD_FRAME
            for self.skip in (0, 16, 24):  # where the data starts in a raw sector: sector 16 of a disc says CD001
                self.size = logical // CD_FRAME * DATA
                if self.read(16 * DATA, 6) == b"\x01CD001":
                    break
            else:
                raise ChdError("this .chd holds no data disc")

    def _at(self, at, n):
        self.f.seek(at)
        return self.f.read(n)

    def _map(self, end):
        """The list of blocks: kind, length and place of each."""
        if not self.packed:
            self.kinds = None
            self.places = struct.unpack(">%dI" % self.count, self._at(self.map_at, 4 * self.count))
            return
        head = self._at(self.map_at, 16)
        size = int.from_bytes(head[:4], "big")
        if self.map_at + 16 + size > end:
            raise ChdError("this .chd is incomplete")
        data = self._at(self.map_at + 16, size)
        length_bits, self_bits = head[12], head[13]
        bits = Bits(data)
        lengths = []
        while len(lengths) < 16:
            n = bits.get(4)
            repeat = 1
            if n == 1:
                n = bits.get(4)
                if n != 1:
                    repeat = bits.get(4) + 3
            lengths += [n] * repeat
        table = _huffman_table(lengths, 8)
        kinds, last = bytearray(), 0
        while len(kinds) < self.count:
            kind = _symbol(table, 8, bits)
            if kind == 7:
                kinds += bytes([last]) * (3 + _symbol(table, 8, bits))
            elif kind == 8:
                n = _symbol(table, 8, bits) << 4
                kinds += bytes([last]) * (19 + n + _symbol(table, 8, bits))
            else:
                last = kind
                kinds.append(kind)
            if bits.at > size * 8:
                raise ChdError("damaged")
        del kinds[self.count:]
        # each block's numbers: length and checksum, or the earlier block it equals. There are two million of them, so no Bits here
        place, same = int.from_bytes(head[4:10], "big"), 0
        places, sizes = array.array("Q", bytes(8 * self.count)), array.array("I", bytes(4 * self.count))
        pos, data, number = bits.at, data + bytes(8), int.from_bytes
        both, length_mask, self_mask = length_bits + 16, (1 << length_bits) - 1, (1 << self_bits) - 1
        for i, kind in enumerate(kinds):
            if kind < 4:
                n = number(data[pos >> 3:(pos >> 3) + 8], "big") >> (64 - (pos & 7) - length_bits) & length_mask
                pos += both
                places[i], sizes[i] = place, n
                place += n
            elif kind == 4:
                pos += 16
                places[i], sizes[i] = place, self.hunk
                place += self.hunk
            elif kind == 5:
                same = number(data[pos >> 3:(pos >> 3) + 8], "big") >> (64 - (pos & 7) - self_bits) & self_mask
                pos += self_bits
                places[i] = same
            elif kind in (9, 10):
                same += kind - 9
                kinds[i], places[i] = 5, same
            else:
                raise ChdError("this .chd only holds the changes to another .chd")
        self.kinds, self.places, self.sizes = kinds, places, sizes

    def block(self, i):
        """Block `i`, unpacked."""
        if self.last[0] == i:
            return self.last[1]
        if self.kinds is None:
            out = self._at(self.places[i] * self.hunk, self.hunk) if self.places[i] else bytes(self.hunk)
        elif self.kinds[i] == 5:
            if self.places[i] >= i:
                raise ChdError("damaged")
            out = self.block(self.places[i])
        else:
            out = self._at(self.places[i], self.sizes[i])
            if self.kinds[i] < 4:
                out = self._unpack(self.codecs[self.kinds[i]], out)
        if len(out) != self.hunk:
            raise ChdError("damaged (block %d)" % i)
        self.last = (i, out)
        return out

    def _unpack(self, codec, src):
        try:
            if codec in CODECS and codec != b"cdfl":
                return CODECS[codec](src, self.hunk)
            frames = self.hunk // CD_FRAME
            if codec == b"cdfl":
                raw = CODECS[codec](src, frames * CD_SECTOR)
            elif codec in CD_CODECS:
                head = (frames + 7) // 8
                wide = 2 if self.hunk < 65536 else 3
                n = int.from_bytes(src[head:head + wide], "big")
                raw = CD_CODECS[codec](src[head + wide:head + wide + n], frames * CD_SECTOR)
            else:
                raise ChdError("this .chd is packed in a way that is not supported (%s)" % codec.decode("latin-1"))
        except (zlib.error, IndexError, struct.error, OverflowError) as e:
            raise ChdError("damaged (%s)" % e)
        # the subchannels, and the parts of a sector that can be computed, are left empty: nothing here reads them
        return b"".join(raw[i * CD_SECTOR:(i + 1) * CD_SECTOR] + bytes(CD_FRAME - CD_SECTOR) for i in range(frames))

    def read(self, offset, n):
        """The disc's bytes; fewer at its end, as a file gives them."""
        n = max(0, min(n, self.size - offset))
        out = []
        while n:
            if self.frames:
                sector, at = divmod(offset, DATA)
                i, frame = divmod(sector, self.frames)
                at, take = at + frame * CD_FRAME + self.skip, min(n, DATA - at)
            else:
                i, at = divmod(offset, self.hunk)
                take = min(n, self.hunk - at)
            out.append(self.block(i)[at:at + take])
            offset, n = offset + take, n - take
        return b"".join(out)
