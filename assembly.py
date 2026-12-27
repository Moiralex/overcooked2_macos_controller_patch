"""Build-specific ECMA-335 edits for the original Overcooked! 2 macOS DLL."""
import hashlib
from struct import pack, pack_into, unpack_from

BASE = '8d548c632f48b07883e4e9861ddb834588f6edca9ff56920316daf5e33647159'
MD = 0x12857c
SECTION = 0x29e000  # next 8192-aligned RVA after .reloc
METHODS = 0x16ddee - 3818 * 18
# Metadata stream layout and row widths are fixed by the exact build fingerprint.
WIDTH = {0:12, 1:10, 2:18, 4:10, 6:18, 8:8, 9:4, 10:12, 11:8, 12:12,
         14:10, 15:8, 17:4, 18:4, 20:8, 21:4, 23:10, 24:6, 25:6, 26:4,
         27:4, 28:10, 29:6, 32:28, 35:28, 41:4, 42:10, 43:6, 44:4}


def align(data, size=4):
    return data + bytes(-len(data) % size)


def table_rows(stream):
    mask, = unpack_from('<Q', stream, 8)
    ids = [i for i in range(64) if mask & (1 << i)]
    pos = 24 + 4 * len(ids)
    rows = {}
    for i, count in zip(ids, unpack_from(f'<{len(ids)}I', stream, 24)):
        end = pos + WIDTH[i] * count
        rows[i] = bytearray(stream[pos:end])
        pos = end
    if any(stream[pos:]) or len(stream) - pos > 4:
        raise ValueError('Unexpected CLI table layout')
    return rows


def add(heap, data):
    offset = len(heap)
    heap.extend(data)
    return offset


def bridge(streams, library, refresh, direct):
    tables, strings, _, _, blobs = streams
    rows = table_rows(tables)
    # New static type appended after the final original type. Existing tokens
    # keep their row IDs. The P/Invokes omit optional parameter metadata.
    name = add(strings, b'OC2Native\0')
    rows[2] += pack('<IIIHHH', 0x100181, name, 0, (0xb3 << 2) | 1, 14818, 17591)
    rows[26] = bytearray(pack('<I', add(strings, str(library).encode() + b'\0')))
    rows[28] = bytearray()
    calls = [
        (17591, b'oc_direct\0' if direct else b'oc_bind\0', bytes.fromhex('05 00 02 08 08 0e')),
        (17592, b'oc_read\0', bytes.fromhex('06 00 03 0c 08 08 08')),
    ]
    if refresh:
        calls.extend([
            (17593, b'oc_tick\0', bytes.fromhex('04 00 01 01 08')),
            (17594, b'oc_move\0', bytes.fromhex('07 00 04 01 08 0c 0c 08')),
        ])
    for rid, method, signature in calls:
        name = add(strings, method)
        # PreserveSig, public static hidebysig pinvokeimpl, cdecl ANSI.
        rows[6] += pack('<IHHIIH', 0, 0x80, 0x2096, name, add(blobs, signature), 12887)
        rows[28] += pack('<HHIH', 0x203, (rid << 1) | 1, name, 1)
    return rows


def hook(original, rows, section, rid, prefix):
    offset = (rid - 1) * 18
    start = unpack_from('<I', original, METHODS + offset)[0] - 7168
    flags, stack, length, locals_token = unpack_from('<HHII', original, start)
    if flags != 0x3013:
        raise ValueError('Unexpected method header')
    old = original[start+12:start+12+length]
    code = prefix(old) + old
    # All original branches remain relative to the unchanged original body.
    pack_into('<I', rows[6], offset, SECTION + len(section))
    section.extend(align(pack('<HHII', flags, max(stack, 4 if rid == 12985 else 3), len(code), locals_token) + code))


def read_prefix(old, button):
    # Reuse the game's joystick ID and control index getters, then oc_read.
    # Return values in [-1,1] directly. -2 means use the original Unity path.
    if old[11:14] != bytes.fromhex('0a0602') or len(old) != 32:
        raise ValueError('Unexpected input reader')
    head = old[:19] + bytes([0x17 if button else 0x16])
    head += b'\x28' + pack('<I', 0x06000000 + 17592)
    result = bytes.fromhex('22 00000000 fe02 2a') if button else b'\x2a'
    return head + bytes.fromhex('25 22 000000c0 2e') + bytes([len(result)]) + result + b'\x26'


def patch(original, library, refresh=True, direct=False):
    if hashlib.sha256(original).hexdigest() != BASE:
        raise ValueError('Need an original, supported macOS Assembly-CSharp.dll')
    data = bytearray(original)
    # The four labels belong to Xbox360MacProfile.JoystickNames. Bind filters
    # other names before profile matching, including unknown physical pads.
    header = bytearray(data[MD:MD+108])
    positions = [32, 44, 64, 76, 92]
    streams = []
    for pos in positions:
        start, length = unpack_from('<II', header, pos)
        streams.append(data[MD+start:MD+start+length])
    for slot, pos in enumerate((0x1558c, 0x155d0, 0x15620, 0x15678), 1):
        heap = streams[2]
        size = heap[pos]
        label = f'Microsoft GamePad-{slot}'.encode('utf-16-le')
        if size < len(label)+1 or size >= 128:
            raise ValueError('Unexpected profile label')
        heap[pos:pos+size+1] = bytes([len(label)+1]) + label + bytes(size-len(label))

    rows = bridge(streams, library, refresh, direct)
    section = bytearray()
    # DetectJoystickDevice(this, id, name): skip duplicate physical devices.
    bind = bytes.fromhex('03 04 28') + pack('<I', 0x06000000+17591) + bytes.fromhex('2d 01 2a')
    if direct:
        # oc_direct has already matched the physical name and retained the
        # real Unity ID. Select the Xbox layout for the translated controls.
        # ldstr "Microsoft GamePad-1"; starg.s unityJoystickName
        bind += bytes.fromhex('72 8c550170 10 02')
    hook(original, rows, section, 4020, lambda old: bind)
    hook(original, rows, section, 3819, lambda old: read_prefix(old, False))
    hook(original, rows, section, 3826, lambda old: read_prefix(old, True))

    if refresh:
        # UnityInputDevice.Update: take one snapshot before either side of an
        # axis is read. JoystickId getter is MethodDef 4001.
        tick = bytes.fromhex('02 28 a10f0006 28') + pack('<I', 0x06000000+17593)
        hook(original, rows, section, 4006, lambda old: tick)
        # Update_MovementSuppression(this, dt, Vector3 movement). Observe the
        # incoming X/Z and prior suppression flag without changing either.
        move = bytes.fromhex(
            '02 28 cb01000a '  # object.GetHashCode (per controller instance)
            '0f02 7b7600000a '  # movement.x
            '0f02 7bd800000a '  # movement.z
            '02 7ba2280004 28'
        ) + pack('<I', 0x06000000+17594)
        hook(original, rows, section, 12985, lambda old: move)

    ids = sorted(rows)
    mask = sum(1 << i for i in ids)
    tables = streams[0][:24]
    pack_into('<Q', tables, 8, mask)
    for i in ids:
        tables.extend(pack('<I', len(rows[i]) // WIDTH[i]))
    streams[0] = tables + b''.join(rows[i] for i in ids)
    metadata = header
    for pos, stream in zip(positions, streams):
        stream = align(stream)
        pack_into('<II', metadata, pos, len(metadata), len(stream))
        metadata.extend(stream)
    pack_into('<II', data, 0x410, SECTION + len(section), len(metadata))
    section.extend(metadata)
    # New read/execute PE section, within the existing header padding.
    pack_into('<H', data, 0x86, 5)
    pack_into('<I', data, 0x98+56, SECTION + len(align(section, 8192)))
    raw = align(section, 512)
    pack_into('<8sIIIIIIHHI', data, 0x218, b'.ocinput', len(section), SECTION,
              len(raw), len(data), 0, 0, 0, 0, 0x60000020)
    pack_into('<I', data, 0x9c, unpack_from('<I', data, 0x9c)[0] + len(raw))
    return bytes(data + raw)
