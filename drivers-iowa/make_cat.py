#!/usr/bin/env python3
"""Write an unsigned Windows catalog (.cat) for one driver package: make_cat.py OUT.cat FILE...

Lists each file by SHA-1 and SHA-256 like inf2cat does. PE files use the Authenticode hash,
so signing or re-signing the .sys does not change it. shortcut: no HWID/OS attributes
(Windows Update metadata), use inf2cat when submitting to Microsoft.
"""
import hashlib, os, pathlib, struct, sys, time


def tlv(tag, *parts):
    body = b"".join(parts)
    size = len(body)
    length = size.to_bytes((size.bit_length() + 7) // 8, "big")
    return bytes([tag]) + (bytes([size]) if size < 128 else bytes([128 | len(length)]) + length) + body


def seq(*parts): return tlv(0x30, *parts)
def octets(data): return tlv(0x04, data)


def set_of(items): return tlv(0x31, *sorted(items))


def oid(text):
    first, second, *rest = map(int, text.split("."))
    out = bytearray([first * 40 + second])
    for number in rest:
        out += bytes((number >> shift & 127) | (128 if shift else 0) for shift in range(28, -1, -7)
                     if number >> shift or not shift)
    return tlv(0x06, bytes(out))


MS = "1.3.6.1.4.1.311."
NULL = b"\x05\x00"
HASHES = {"sha1": "1.3.14.3.2.26", "sha256": "2.16.840.1.101.3.4.2.1"}


def attribute(kind, value): return seq(oid(kind), set_of([value]))


def name_value(name, value):
    return seq(tlv(0x1E, name.encode("utf-16-be")), tlv(0x02, bytes.fromhex("10010001")),
               octets((value + "\0").encode("utf-16-le")))


def hashed_bytes(data):
    """Return (is_pe, the bytes Windows hashes)."""
    if data[:2] != b"MZ":
        return False, data
    pe = struct.unpack_from("<I", data, 60)[0]
    if data[pe:pe + 4] != b"PE\0\0" or struct.unpack_from("<H", data, pe + 24)[0] != 0x20B:
        raise ValueError("not a 64-bit PE file")
    checksum, entry = pe + 88, pe + 24 + 112 + 4 * 8
    start, size = struct.unpack_from("<II", data, entry)
    if start and start + size != len(data):
        raise ValueError("data after the signature")
    body = data[:checksum] + data[checksum + 4:entry] + data[entry + 8:start or len(data)]
    return True, body + bytes(-(start or len(data)) % 8)


def member(path, algorithm):
    is_pe, data = hashed_bytes(path.read_bytes())
    digest = hashlib.new(algorithm, data).digest()
    if is_pe:
        kind = seq(oid(MS + "2.1.15"), seq(b"\x03\x01\x00", tlv(0xA0, tlv(0xA2, b"\x80\x00"))))
    else:
        kind = seq(oid(MS + "2.1.25"), tlv(0xA2, b"\x80\x00"))
    return digest, seq(octets(digest), set_of([
        attribute(MS + "12.2.3", b"\x80\x00" if is_pe else b"\x82\x00"),
        attribute(MS + "12.2.1", name_value("OSAttr", "2:10.0")),
        attribute(MS + "12.2.1", name_value("File", path.name.lower())),
        attribute(MS + "2.1.4", seq(kind, seq(seq(oid(HASHES[algorithm]), NULL), octets(digest)))),
    ]))


def catalog(paths):
    members = seq(*(der for _, der in sorted(member(p, a) for p in paths for a in HASHES)))
    now = time.gmtime(int(os.environ.get("SOURCE_DATE_EPOCH") or time.time()))
    trust_list = seq(
        seq(oid(MS + "12.1.1")), octets(hashlib.sha256(members).digest()[:16]),  # the list's name: same files, same name
        tlv(0x17, time.strftime("%y%m%d%H%M%SZ", now).encode()),
        seq(oid(MS + "12.1.3"), NULL),
        members,
        tlv(0xA0, seq(seq(oid(MS + "12.2.1"), octets(name_value("OSAttr", "2:10.0"))))))
    return seq(oid("1.2.840.113549.1.7.2"), tlv(0xA0, seq(
        b"\x02\x01\x01", tlv(0x31), seq(oid(MS + "10.1"), tlv(0xA0, trust_list)), tlv(0x31))))


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    pathlib.Path(sys.argv[1]).write_bytes(catalog([pathlib.Path(p) for p in sys.argv[2:]]))
