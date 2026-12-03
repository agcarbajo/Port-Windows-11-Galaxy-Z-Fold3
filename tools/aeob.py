"""Parser/serializer for Qualcomm QCDX ACPI extension blobs (qcdxkm*.bin).

Container: 52-byte header (size, magic 0x80807070, version, count, entry size, 32-byte name)
followed by `count` 12-byte entries (method fourcc, offset, length). Each method body is an
ACPI_EVAL_OUTPUT_BUFFER ('AeoB', Length, Count, ACPI_METHOD_ARGUMENT[]).
"""
import struct
import sys

INT, STR, BUF, PKG = 0, 1, 2, 3


def parse_args(b, off, end, count=None):
    out = []
    while off < end and (count is None or len(out) < count):
        t, n = struct.unpack_from('<HH', b, off)
        data = b[off + 4:off + 4 + n]
        if t == INT:
            v = int.from_bytes(data, 'little')
        elif t == STR:
            v = data.rstrip(b'\0').decode('latin1')
        elif t == BUF:
            v = bytes(data)
        elif t == PKG:
            v = parse_args(b, off + 4, off + 4 + n)
        else:
            raise ValueError(f'type {t} at {off:#x}')
        out.append((t, v, n))
        off += 4 + n
    return out


def ser_args(items):
    out = b''
    for t, v, n in items:
        if t == INT:
            data = v.to_bytes(n, 'little')
        elif t == STR:
            data = v.encode('latin1') + b'\0'
            if len(data) < n:
                data += b'\0' * (n - len(data))
        elif t == BUF:
            data = v
        else:
            data = ser_args(v)
        out += struct.pack('<HH', t, len(data)) + data
    return out


def load(path, selected=None, list_only=False):
    with open(path, 'rb') as stream:
        b = stream.read()
    size, magic, ver, count, esz = struct.unpack_from('<IIIII', b, 0)
    assert magic == 0x80807070 and esz == 12 and size == 52, (hex(magic), esz, size)
    name = b[20:52]
    methods = []
    for i in range(count):
        cc, off, ln = struct.unpack_from('<III', b, 52 + 12 * i)
        method = struct.pack('<I', cc).decode()
        if off < 52 + 12 * count or ln < 12 or off + ln > len(b):
            raise ValueError(f'Invalid method extent: {method}')
        sig, length, n = struct.unpack_from('<4sII', b, off)
        assert sig == b'AeoB' and length == ln, (sig, length, ln)
        if selected is not None and method != selected:
            continue
        args = [] if list_only else parse_args(b, off + 12, off + ln, n)
        methods.append([method, args, b[off:off + ln]])
    if selected is not None and not methods:
        raise ValueError(f'Method not found: {selected}')
    return b, (size, magic, ver, count, esz, name), methods


def save(header, methods):
    size, magic, ver, count, esz, name = header
    body = b''
    table = b''
    base = 52 + 12 * len(methods)
    for cc, args, _ in methods:
        payload = ser_args(args)
        blob = struct.pack('<4sII', b'AeoB', 12 + len(payload), len(args)) + payload
        table += struct.pack('<III', struct.unpack('<I', cc.encode())[0], base + len(body), len(blob))
        body += blob
    return struct.pack('<IIIII', size, magic, ver, len(methods), esz) + name + table + body


def show(items, depth=0, path=()):
    for k, (t, v, n) in enumerate(items):
        p = path + (k,)
        if t == PKG:
            head = v[0][1] if v and v[0][0] == STR else ''
            print('  ' * depth + f'{list(p)} PKG[{len(v)}] {head}')
            show(v, depth + 1, p)
        else:
            print('  ' * depth + f'{list(p)} {["INT", "STR", "BUF"][t]} {v if t != BUF else v.hex()}')


def load_resource(path):
    with open(path, 'rb') as stream:
        raw = stream.read()
    if len(raw) < 8 or raw[:4] != b'AeoB' or struct.unpack_from('<I', raw, 4)[0] != len(raw):
        raise ValueError('Require a length-bounded resource argument buffer')
    args = parse_args(raw, 8, len(raw))
    assert ser_args(args) == raw[8:], 'resource round-trip mismatch'
    return args


if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[2] == '--property':
        raw, header, methods = load(sys.argv[1], list_only=True)
        needle = sys.argv[3].encode('ascii') + b'\0'
        def matches(items, path=()):
            for index, (kind, value, size) in enumerate(items):
                if kind == PKG:
                    if value and value[0][0] == STR and value[0][1] == sys.argv[3]:
                        print(list(path + (index,)), value)
                    matches(value, path + (index,))
        for name, _, blob in methods:
            if needle in blob:
                print('Method:', name)
                _, _, selected = load(sys.argv[1], selected=name)
                matches(selected[0][1])
        sys.exit(0)
    if len(sys.argv) > 2 and sys.argv[2] == '--resource':
        show(load_resource(sys.argv[1]))
        sys.exit(0)
    selected = sys.argv[2] if len(sys.argv) > 2 and sys.argv[2] != '--list' else None
    list_only = len(sys.argv) > 2 and sys.argv[2] == '--list'
    raw, header, methods = load(sys.argv[1], selected, list_only)
    if selected is None and not list_only:
        assert save(header, methods) == raw, 'round-trip mismatch'
    if selected is not None:
        print('Selected method only; other method argument bodies were not decoded')
        for cc, args, blob in methods:
            assert struct.pack('<4sII', b'AeoB', len(blob), len(args)) + ser_args(args) == blob, 'selected method round-trip mismatch'
            show(args)
    else:
        for cc, args, blob in methods:
            print(cc, len(blob), struct.unpack_from('<I', blob, 8)[0])
