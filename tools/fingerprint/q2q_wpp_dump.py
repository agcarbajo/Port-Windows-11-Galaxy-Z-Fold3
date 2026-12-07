"""q2q_wpp_dump (2026-12-07, fingerprint front): list the raw WPP events of an ETL (no TMF needed) that belong to the trace
GUIDs of a q2q_wpp_map.py map, with the message number, the code site / line from the map and the argument bytes.
usage: q2q_wpp_dump.py <trace.etl> <map.json> [--all]"""
import collections
import json
import re
import struct
import sys
import uuid

b = open(sys.argv[1], 'rb').read()
m = json.load(open(sys.argv[2]))
idx = collections.defaultdict(list)
for e in m:
    if e['guid']:
        idx[(e['guid'], e['msg'])].append(e)
guids = {uuid.UUID(g).bytes_le: g for g, _ in idx}
SRC = re.compile(rb'Z:\\b\\WP\\TrEE\\main\\latest\\')
for mt in re.finditer(rb'(..)\x00\x90(..)\xaa\x00', b, re.S):
    h = mt.start()
    size = struct.unpack_from('<H', b, h)[0]
    msg = struct.unpack_from('<H', b, h + 4)[0]
    g = b[h + 8:h + 24]
    if g not in guids or size < 40 or size > 1024:
        continue
    ev = b[h:h + size]
    args = ev[40:]
    gs = guids[g]
    info = idx.get((gs, msg), [{}])[0]
    text = re.sub(rb'[^\x20-\x7e]', b'.', SRC.sub(b'', args)).decode()
    print('%08x %s msg %3d site %s line %s | %s | %s' % (h, gs[:8], msg, info.get('at'), info.get('line'), args[-12:].hex(' '), text[:80]))
