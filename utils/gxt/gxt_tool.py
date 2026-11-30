import json
import struct
import sys


def read_gxt(path):
    data = open(path, 'rb').read()
    assert data[0:4] == b'TABL', 'Expected TABL header'
    tabl_sz = struct.unpack_from('<I', data, 4)[0]
    tabl = []
    for i in range(0, tabl_sz, 12):
        name_raw, toff = struct.unpack_from('<8sI', data, 8 + i)
        tabl.append((name_raw.split(b'\x00')[0].decode('ascii'), toff))

    tables = {}
    for idx, (tname, toff) in enumerate(tabl):
        pos = toff
        if idx > 0:
            sub_name = data[pos:pos + 8].split(b'\x00')[0].decode('ascii')
            assert sub_name == tname
            pos += 8
        assert data[pos:pos + 4] == b'TKEY'
        tkey_sz = struct.unpack_from('<I', data, pos + 4)[0]
        tkey = data[pos + 8:pos + 8 + tkey_sz]
        pos += 8 + tkey_sz
        assert data[pos:pos + 4] == b'TDAT'
        tdat_sz = struct.unpack_from('<I', data, pos + 4)[0]
        tdat = data[pos + 8:pos + 8 + tdat_sz]

        entries = {}
        for i in range(0, tkey_sz, 12):
            voff, key_raw = struct.unpack_from('<I8s', tkey, i)
            k = key_raw.split(b'\x00')[0].decode('ascii')
            end = voff
            while end + 1 < tdat_sz and (tdat[end] != 0 or tdat[end + 1] != 0):
                end += 2
            entries[k] = tdat[voff:end].decode('utf-16-le')
        tables[tname] = entries
    return tables


def write_gxt(tables, out_path):
    # MAIN must be first, followed by sorted sub-tables
    table_names = ['MAIN'] + sorted(k for k in tables.keys() if k != 'MAIN')
    tabl_sz = len(table_names) * 12
    header_sz = 8 + tabl_sz

    chunks = []
    tabl_entries = []
    cur_offset = header_sz

    for idx, tname in enumerate(table_names):
        entries = tables[tname]
        # TKEY entries must be sorted by ASCII key for CKeyArray::BinarySearch
        sorted_keys = sorted(entries.keys(), key=lambda s: s.encode('ascii'))
        tdat_parts = []
        tkey_parts = []
        tdat_off = 0
        for k in sorted_keys:
            val_bytes = entries[k].encode('utf-16-le') + b'\x00\x00'
            k_bytes = k.encode('ascii')[:8].ljust(8, b'\x00')
            tkey_parts.append(struct.pack('<I8s', tdat_off, k_bytes))
            tdat_parts.append(val_bytes)
            tdat_off += len(val_bytes)

        tkey_blob = b''.join(tkey_parts)
        tdat_blob = b''.join(tdat_parts)
        if len(tdat_blob) % 4 != 0:
            tdat_blob += b'\x00' * (4 - (len(tdat_blob) % 4))

        tabl_entries.append((tname, cur_offset))
        table_blob = bytearray()
        if idx > 0:
            table_blob += tname.encode('ascii')[:8].ljust(8, b'\x00')
        table_blob += b'TKEY' + struct.pack('<I', len(tkey_blob)) + tkey_blob
        table_blob += b'TDAT' + struct.pack('<I', len(tdat_blob)) + tdat_blob
        chunks.append(bytes(table_blob))
        cur_offset += len(table_blob)

    tabl_blob = bytearray(b'TABL' + struct.pack('<I', tabl_sz))
    for tname, off in tabl_entries:
        tabl_blob += struct.pack('<8sI', tname.encode('ascii')[:8].ljust(8, b'\x00'), off)

    with open(out_path, 'wb') as f:
        f.write(tabl_blob)
        for c in chunks:
            f.write(c)


if __name__ == '__main__':
    cmd = sys.argv[1]
    if cmd == 'export':
        tables = read_gxt(sys.argv[2])
        with open(sys.argv[3], 'w', encoding='utf-8') as f:
            json.dump(tables, f, ensure_ascii=False, indent=2)
        print(f'Exported {len(tables)} tables ({sum(len(v) for v in tables.values())} keys) to {sys.argv[3]}')
    elif cmd == 'build':
        tables = json.load(open(sys.argv[2], 'r', encoding='utf-8'))
        if len(sys.argv) > 4:
            overrides = json.load(open(sys.argv[4], 'r', encoding='utf-8'))
            for tname, kv in overrides.items():
                if tname in tables:
                    tables[tname].update(kv)
        write_gxt(tables, sys.argv[3])
        print(f'Built GXT {sys.argv[3]} ({len(tables)} tables, {sum(len(v) for v in tables.values())} keys)')
    elif cmd == 'verify':
        t1 = read_gxt(sys.argv[2])
        write_gxt(t1, sys.argv[3])
        t2 = read_gxt(sys.argv[3])
        assert t1 == t2, 'Roundtrip mismatch!'
        print(f'Roundtrip verified OK: {len(t2)} tables, {sum(len(v) for v in t2.values())} keys')
