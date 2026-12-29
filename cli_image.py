"""Small, conservative PE/CLI reader and writer for Unity Mono assemblies.

Offsets within records follow ECMA-335 II.22–25 and the PE32/PE32+ format.
No game RVAs, metadata row numbers or game-specific offsets live here.
"""
import struct
from struct import pack, pack_into, unpack_from


def require(condition, message):
    if not condition:
        raise ValueError(message)


def up(value, boundary=4):
    return (value + boundary - 1) // boundary * boundary


def padded(data, boundary=4):
    return data + bytes(up(len(data), boundary) - len(data))


def compact(n):
    if 0 <= n < 128:
        return bytes([n])
    if 128 <= n < 0x4000:
        return pack('>H', n | 0x8000)
    require(0x4000 <= n < 0x20000000, 'Invalid compressed integer')
    return pack('>I', n | 0xc0000000)


def blob(heap, offset):
    require(0 <= offset < len(heap), 'Invalid heap offset')
    lead = heap[offset]
    require(lead < 224, 'Reserved compressed length')
    length = 1 if lead < 128 else 2 if lead < 192 else 4
    size = int.from_bytes(heap[offset:offset+length], 'big') & {1:127,2:16383,4:0x1fffffff}[length]
    start = offset + length
    require(start + size <= len(heap), 'Truncated blob')
    return bytes(heap[start:start+size])


# Numbers are simple table indices. Tuples encode (tag bits, target tables...).
TYPE = (2, 2, 1, 27)
METHOD = (1, 6, 10)
OWNER = (1, 2, 6)
ATTR = (5,6,4,1,2,8,9,10,0,14,23,20,17,26,27,32,35,38,39,40,42,44,43)
IMPL = (2,38,35,39)
SCHEMA = {
    0: 'Hsggg', 1: [(2,0,26,35,1),'s','s'], 2: ['I','s','s',TYPE,4,6],
    4: 'Hsb', 6: ['I','H','H','s','b',8], 8: 'HHs', 9: [2,TYPE],
    10: [(3,2,1,26,6,27),'s','b'], 11: ['H',(2,4,8,23),'b'],
    12: [ATTR,(3,6,10),'b'], 13: [(1,4,8),'b'], 14: ['H',(2,2,6,32),'b'],
    15: ['H','I',2], 16: ['I',4], 17: 'b', 18: [2,20], 20: ['H','s',TYPE],
    21: [2,23], 23: 'Hsb', 24: ['H',6,(1,20,23)], 25: [2,METHOD,METHOD],
    26: 's', 27: 'b', 28: ['H',(1,4,6),'s',26], 29: ['I',4],
    32: 'IHHHHIbss', 33: 'I', 34: 'III', 35: 'HHHHIbssb', 36: ['I',35],
    37: ['I','I','I',35], 38: 'Isb', 39: ['I','I','s','s',IMPL],
    40: ['I','I','s',IMPL], 41: [2,2], 42: ['H','H',OWNER,'s'],
    43: [METHOD,'b'], 44: [42,TYPE],
}


def formats(counts, heaps):
    def field(spec):
        if isinstance(spec, str):
            if spec in 'HI':
                return spec
            return 'I' if heaps & {'s':1, 'g':2, 'b':4}[spec] else 'H'
        bits, *targets = spec if isinstance(spec, tuple) else (0, spec)
        return 'I' if max(counts.get(k, 0) for k in targets) >= (65536 >> bits) else 'H'
    return {i: struct.Struct('<' + ''.join(field(f) for f in schema))
            for i, schema in SCHEMA.items()}


class Image:
    def __init__(self, data):
        self.data = data
        require(data[:2] == b'MZ', 'Expected a PE assembly')
        pe = self.pe = self.u32(60)
        require(data[pe:pe+4] == b'PE\0\0', 'Invalid PE header')
        opt = self.opt = pe + 24
        magic = self.u16(opt)
        require(magic in (0x10b, 0x20b), 'Unsupported PE format')
        dirs = opt + (96 if magic == 0x10b else 112)
        require(self.u32(dirs-4) >= 15 and not self.u32(dirs+32), 'Missing CLI or signed PE')
        self.sa, self.fa = unpack_from('<II', data, opt+32)
        require(0 < self.fa <= self.sa <= 65536, 'Unexpected PE alignment')
        self.sections = []
        self.table = opt + self.u16(pe+20)
        for i in range(self.u16(pe+6)):
            name, size, va, length, start = unpack_from('<8sIIII', data, self.table + 40*i)
            require(start + length <= len(data), 'Section extends outside file')
            self.sections.append((name.rstrip(b'\0'), size, va, length, start))
        require(self.sections, 'No PE sections')
        self.cli = self.offset(self.u32(dirs + 14*8), 72)
        require(not self.u32(self.cli+16) & 8, 'Strong-named assemblies are unsupported')
        self.md = self.offset(self.u32(self.cli+8), self.u32(self.cli+12))
        require(data[self.md:self.md+4] == b'BSJB', 'Missing managed metadata')
        pos = self.md + 16 + up(self.u32(self.md+12))
        count = self.u16(pos+2)
        pos += 4
        self.streams, self.positions = {}, {}
        for _ in range(count):
            offset, length = unpack_from('<II', data, pos)
            end = data.index(0, pos+8, pos+40)
            name = data[pos+8:end].decode('ascii')
            require(name not in self.streams and offset+length <= self.u32(self.cli+12),
                    'Invalid metadata stream')
            self.positions[name] = pos - self.md
            self.streams[name] = bytearray(data[self.md+offset:self.md+offset+length])
            pos = up(end+1)
        require({'#~','#Strings','#US','#Blob','#GUID'} <= self.streams.keys(),
                'Unsupported metadata streams')
        self.header = data[self.md:pos]
        tables = self.streams['#~']
        self.heaps = tables[6]
        require(not self.heaps & ~7, 'Unsupported metadata flags')
        mask, = unpack_from('<Q', tables, 8)
        ids = [i for i in range(64) if mask >> i & 1]
        require(set(ids) <= SCHEMA.keys(), 'Unsupported metadata table')
        counts = dict(zip(ids, unpack_from(f'<{len(ids)}I', tables, 24)))
        self.fmt = formats(counts, self.heaps)
        pos = 24 + 4*len(ids)
        self.rows = {}
        for i in ids:
            end = pos + counts[i] * self.fmt[i].size
            require(end <= len(tables), 'Truncated metadata table')
            self.rows[i] = tables[pos:end]
            pos = end
        require(len(tables)-pos <= 4 and not any(tables[pos:]), 'Unrecognized table layout')
        self.extra = bytearray()
        self.new_va = up(max(va+max(size, length) for _,size,va,length,_ in self.sections), self.sa)

    def u16(self, pos):
        return unpack_from('<H', self.data, pos)[0]

    def u32(self, pos):
        return unpack_from('<I', self.data, pos)[0]

    def offset(self, rva, size=1):
        for _, _, va, length, start in self.sections:
            if va <= rva and rva + size <= va + length:
                return start + rva - va
        raise ValueError('Unmapped section address')

    def count(self, table):
        return len(self.rows.get(table, b'')) // self.fmt[table].size

    def row(self, table, rid):
        require(1 <= rid <= self.count(table), f'Invalid table {table} reference')
        return self.fmt[table].unpack_from(self.rows[table], (rid-1)*self.fmt[table].size)

    def append(self, table, *values):
        self.rows.setdefault(table, bytearray()).extend(self.fmt[table].pack(*values))
        return self.count(table)

    def string(self, pos):
        heap = self.streams['#Strings']
        return heap[pos:heap.index(0, pos)].decode('utf8')

    def add(self, name, data):
        heap = self.streams[name]
        offset = len(heap)
        heap.extend(data)
        return offset

    def body(self, rid):
        rva = self.row(6, rid)[0]
        pos = self.offset(rva)
        if self.data[pos] & 3 == 2:
            length, stack, locals_, header = self.data[pos] >> 2, 8, 0, 1
        else:
            flags, stack, length, locals_ = unpack_from('<HHII', self.data, pos)
            require(flags in (0x3013,0x3003), 'Unexpected method header or exception handlers')
            header = 12
        self.offset(rva, header+length)
        code = self.data[pos+header:pos+header+length]
        require(code and code[-1] == 0x2a, 'Unexpected method ending')
        return code, stack, locals_, 0x3003 if header == 1 else flags

    def rewrite(self, rid, code, stack=0):
        _, oldstack, locals_, flags = self.body(rid)
        pack_into('<I', self.rows[6], (rid-1)*self.fmt[6].size, self.new_va+len(self.extra))
        self.extra.extend(padded(pack('<HHII',flags,max(stack,oldstack),len(code),locals_)+code))

    def metadata(self):
        tables = self.streams['#~'][:24]
        counts = {i:self.count(i) for i in self.rows}
        resized = formats(counts, self.heaps)
        require(all(resized[i].format == self.fmt[i].format for i in counts),
                'Growing a table would change index widths')
        for name, flag in [('#Strings',1),('#Blob',4)]:
            require(self.heaps & flag or up(len(self.streams[name])) < 65536,
                    'Metadata heap needs wider indexes')
        pack_into('<Q',tables,8,sum(1 << i for i in counts))
        for i in sorted(counts):
            tables.extend(pack('<I',counts[i]))
        for i in sorted(counts):
            tables.extend(self.rows[i])
        self.streams['#~'] = tables
        result = bytearray(self.header)
        for name, stream in self.streams.items():
            stream = padded(stream)
            pack_into('<II',result,self.positions[name],len(result),len(stream))
            result.extend(stream)
        return result

    def emit(self, section=b'.ocinput'):
        data = bytearray(self.data)
        count = len(self.sections)
        free = self.table + 40*count
        first = min(start for _,_,_,length,start in self.sections if length)
        require(free+40 <= min(first,self.u32(self.opt+60)) and not any(data[free:free+40]),
                'No section header space')
        require(all(name != section for name,*_ in self.sections), 'Section already present')
        metadata = self.metadata()
        pack_into('<II',data,self.cli+8,self.new_va+len(self.extra),len(metadata))
        content = self.extra + metadata
        raw = padded(content,self.fa)
        data = padded(data,self.fa)
        pack_into('<H',data,self.pe+6,count+1)
        pack_into('<I',data,self.opt+56,self.new_va+up(len(content),self.sa))
        pack_into('<I',data,self.opt+4,self.u32(self.opt+4)+len(raw))
        pack_into('<8sIIIIIIHHI',data,free,section,len(content),self.new_va,len(raw),
                  len(data),0,0,0,0,0x60000020)
        pack_into('<I',data,self.opt+64,0)
        return bytes(data+raw)
