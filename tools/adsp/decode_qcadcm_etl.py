"""Host-only: prints the qcadcm8350.sys log lines found in an ETL (2026-12-06, ad6).
qcadcm's log helper (rva 0x2ac0) formats the message with _vsnprintf_s and passes the text to WPP as a string argument, so the
ASCII text is in the event payload and no TMF is needed. MESSAGE_TRACE records (u16 size, u8 0, u8 0x90, ...) are walked as in
decode_scsb2.py; every printable ASCII run of >= 6 bytes in a record's arguments is printed with the record time stamp order.
usage: decode_qcadcm_etl.py <adsp.etl> [--grep REGEX]
"""
import re
import struct
import sys
import uuid


def main():
    data = open(sys.argv[1], 'rb').read()
    pat = re.compile(sys.argv[sys.argv.index('--grep') + 1]) if '--grep' in sys.argv else None
    i, rows = 0, []
    while i < len(data) - 48:
        if data[i + 3] == 0x90 and data[i + 2] == 0:
            size = struct.unpack_from('<H', data, i)[0]
            if 40 <= size <= 0x1000 and i + size <= len(data):
                ts = struct.unpack_from('<Q', data, i + 24)[0]
                guid = str(uuid.UUID(bytes_le=data[i + 8:i + 24]))
                texts = [m.group().decode() for m in re.finditer(rb'[\x20-\x7e]{6,}', data[i + 40:i + size])]
                if texts:
                    rows.append((ts, guid, ' | '.join(texts)))
                i += size
                continue
        i += 1
    rows.sort()
    for ts, guid, text in rows:
        if pat is None or pat.search(text):
            print(ts, guid[:8], text)
    print('records with text:', len(rows), file=sys.stderr)


if __name__ == '__main__':
    main()
