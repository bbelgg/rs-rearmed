#!/usr/bin/env python3
"""An APK put together and signed, with Python's standard library alone: the owner's PC needs no JDK, Gradle or
build-tools for it (Linux, macOS or Windows).

    pack_apk.py BASE.apk OUT.apk [--dex FILE] [--lib ABI=DIR]... [--asset NAME=FILE]... --key DIR

BASE.apk is the app's own part (its manifest and resources, compiled by aapt2 where the app is released or developed;
nothing of a game). --lib's *.so go in uncompressed at 16 KB boundaries, so Android maps them from the APK as they
are (android:extractNativeLibs="false") on phones of 4 KB and 16 KB pages alike. The signature is APK Signature Scheme
v2 (Android 7 and up), with the owner's own key, made in DIR the first time (RSA 2048, a self-signed certificate):
Android takes an update of the app only with the same key, and removing the app removes its folder with the saves, so
the key is kept, for its owner alone to read. Never in the repository, and never in an APK.
"""
import argparse
import hashlib
import json
import os
import secrets
import struct
import sys
import zipfile
import zlib

ALIGN_LIB, ALIGN = 16384, 4
CHUNK = 1 << 20
SIG_RSA_PKCS1_SHA256 = 0x0103


# --- the key --------------------------------------------------------------------------------------------------------
def is_prime(n):
    for p in (2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37):
        if n % p == 0:
            return n == p
    d, s = n - 1, 0
    while d % 2 == 0:
        d, s = d // 2, s + 1
    for _ in range(40):  # Miller and Rabin's
        x = pow(secrets.randbelow(n - 3) + 2, d, n)
        if x in (1, n - 1):
            continue
        for _ in range(s - 1):
            x = x * x % n
            if x == n - 1:
                break
        else:
            return False
    return True


def prime(bits):
    while True:
        p = secrets.randbits(bits) | 3 << bits - 2 | 1
        if p % 65537 != 1 and is_prime(p):
            return p


def der(tag, *parts):
    body = b"".join(parts)
    n = len(body)
    size = bytes([n]) if n < 128 else (lambda b: bytes([0x80 | len(b)]) + b)(n.to_bytes((n.bit_length() + 7) // 8, "big"))
    return bytes([tag]) + size + body


def der_int(n):
    return der(2, n.to_bytes(n.bit_length() // 8 + 1, "big"))


RSA = der(0x30, bytes.fromhex("06092a864886f70d010101"), b"\x05\x00")
SHA256_RSA = der(0x30, bytes.fromhex("06092a864886f70d01010b"), b"\x05\x00")
DIGEST_INFO = bytes.fromhex("3031300d060960864801650304020105000420")


def sign(key, data):
    """RSASSA-PKCS1-v1_5 with SHA-256."""
    n, d = key["n"], key["d"]
    k = (n.bit_length() + 7) // 8
    t = DIGEST_INFO + hashlib.sha256(data).digest()
    m = int.from_bytes(b"\x00\x01" + b"\xff" * (k - len(t) - 3) + b"\x00" + t, "big")
    return pow(m, d, n).to_bytes(k, "big")


def public_key(key):
    return der(0x30, RSA, der(3, b"\x00", der(0x30, der_int(key["n"]), der_int(65537))))


def certificate(key):
    name = der(0x30, der(0x31, der(0x30, bytes.fromhex("0603550403"), der(0x0C, b"RS Re-ARMed (this owner's own build)"))))
    valid = der(0x30, der(0x17, b"250101000000Z"), der(0x18, b"20750101000000Z"))
    body = der(0x30, der(0xA0, der_int(2)), der_int(key["serial"]), SHA256_RSA, name, valid, name, public_key(key))
    return der(0x30, body, SHA256_RSA, der(3, b"\x00", sign(key, body)))


def load_key(folder):
    path = os.path.join(folder, "android-signing-key.json")
    try:
        with open(path) as f:
            return json.load(f)
    except FileNotFoundError:
        pass
    while True:
        p, q = prime(1024), prime(1024)
        if p != q and (p * q).bit_length() == 2048:
            break
    key = {"n": p * q, "d": pow(65537, -1, (p - 1) * (q - 1)), "serial": secrets.randbits(63) | 1}
    os.makedirs(folder, exist_ok=True)
    fd = os.open(path + ".tmp", os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "w") as f:
        json.dump(key, f)
    os.replace(path + ".tmp", path)
    print("a signing key of your own was made: %s (keep it: an update needs the same)" % path)
    return key


# --- the ZIP: written by hand, as zipfile can't place an entry's data at a boundary ----------------------------------
class Apk:
    """Entries go straight to the file, so an APK of gigabytes needs no memory."""

    def __init__(self, path):
        self.f = open(path, "w+b")
        self.entries = []

    def add(self, name, source, store, align=ALIGN):
        """source: bytes, or a file's path (stored)."""
        name = name.encode()
        size = len(source) if isinstance(source, bytes) else os.path.getsize(source)
        data, method = source, 0
        if not store:
            z = zlib.compressobj(9, zlib.DEFLATED, -15)
            data = z.compress(source) + z.flush()
            method = 8
            if len(data) >= size:
                data, method = source, 0
        at = self.f.tell()
        extra = b""
        if method == 0:  # an extra field that pads the data to its boundary (0xD935, as zipalign's)
            pad = -(at + 30 + len(name) + 6) % align
            extra = struct.pack("<HHH", 0xD935, 2 + pad, align if align < 65536 else 0) + b"\0" * pad
        self.f.write(b"\0" * 30 + name + extra)
        crc = 0
        packed = 0
        if isinstance(data, bytes):
            crc, packed = zlib.crc32(source), len(data)
            self.f.write(data)
        else:
            with open(data, "rb") as g:
                for b in iter(lambda: g.read(CHUNK), b""):
                    crc, packed = zlib.crc32(b, crc), packed + len(b)
                    self.f.write(b)
        end = self.f.tell()
        if end >= 0xFFFFFFFF:
            sys.exit("the APK would be over 4 GB, which Android doesn't install")
        head = struct.pack("<HHHHHIIIHH", 20, 0x800, method, 0, 0x21, crc, packed, size, len(name), len(extra))
        self.f.seek(at)
        self.f.write(b"PK\x03\x04" + head)
        self.f.seek(end)
        self.entries.append((name, head, at))

    def finish(self, key):
        body_end = self.f.tell()
        cd = b"".join(b"PK\x01\x02" + struct.pack("<H", 20) + head[:26 - 2] + struct.pack("<HHHHII", 0, 0, 0, 0, 0, at) + name
                      for name, head, at in self.entries)
        # (the central header has the local one's fields, with its own extra field empty)
        def end_record(cd_at):
            return b"PK\x05\x06" + struct.pack("<HHHHIIH", 0, 0, len(self.entries), len(self.entries), len(cd), cd_at, 0)
        block = signing_block(key, self.content_digest(body_end, cd, end_record(body_end)))
        self.f.seek(body_end)
        self.f.write(block + cd + end_record(body_end + len(block)))
        self.f.close()

    def content_digest(self, body_end, cd, eocd):
        """v2's digest: of each 1 MB of the entries, the central directory and the end record (whose offset reads as the
        signing block's), then of those."""
        digests = []
        self.f.seek(0)
        left = body_end
        while left:
            b = self.f.read(min(CHUNK, left))
            left -= len(b)
            digests.append(hashlib.sha256(b"\xa5" + struct.pack("<I", len(b)) + b).digest())
        for part in (cd, eocd):
            for i in range(0, len(part), CHUNK):
                b = part[i:i + CHUNK]
                digests.append(hashlib.sha256(b"\xa5" + struct.pack("<I", len(b)) + b).digest())
        return hashlib.sha256(b"\x5a" + struct.pack("<I", len(digests)) + b"".join(digests)).digest()


def lp(*parts):  # a length before what follows
    b = b"".join(parts)
    return struct.pack("<I", len(b)) + b


def signing_block(key, digest):
    alg = struct.pack("<I", SIG_RSA_PKCS1_SHA256)
    signed = lp(lp(alg, lp(digest))) + lp(lp(certificate(key))) + lp()
    signer = lp(signed) + lp(lp(alg, lp(sign(key, signed)))) + lp(public_key(key))
    value = lp(lp(signer))
    pair = struct.pack("<QI", len(value) + 4, 0x7109871A) + value
    # padded so that the central directory is at a page's boundary, whatever tool reads it
    size = len(pair) + 8 + 16
    pad = -(size + 8 + 12) % 4096
    pair += struct.pack("<QI", pad + 4, 0x42726577) + b"\0" * pad
    size = len(pair) + 8 + 16
    return struct.pack("<Q", size) + pair + struct.pack("<Q", size) + b"APK Sig Block 42"


def main(argv):
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    p.add_argument("base")
    p.add_argument("out")
    p.add_argument("--dex", action="append", default=[])
    p.add_argument("--lib", action="append", default=[], metavar="ABI=DIR")
    p.add_argument("--asset", action="append", default=[], metavar="NAME=FILE")
    p.add_argument("--key", required=True)
    a = p.parse_args(argv)
    key = load_key(a.key)
    apk = Apk(a.out + ".tmp")
    with zipfile.ZipFile(a.base) as z:
        for i in z.infolist():
            if i.filename.startswith("META-INF/"):
                continue
            # (Android reads resources.arsc in place: uncompressed, at 4 bytes)
            apk.add(i.filename, z.read(i), i.compress_type == zipfile.ZIP_STORED or i.filename == "resources.arsc")
    for n, d in enumerate(a.dex):
        with open(d, "rb") as f:
            apk.add("classes%s.dex" % (n + 1 if n else ""), f.read(), False)
    for spec in a.lib:
        abi, folder = spec.split("=", 1)
        for f in sorted(os.listdir(folder)):
            if f.endswith(".so"):
                apk.add("lib/%s/%s" % (abi, f), os.path.join(folder, f), True, ALIGN_LIB)
    for spec in a.asset:
        name, f = spec.split("=", 1)
        apk.add("assets/" + name, f, True)
    apk.finish(key)
    os.replace(a.out + ".tmp", a.out)
    print("%s: %.1f MB" % (a.out, os.path.getsize(a.out) / 1e6))


if __name__ == "__main__":
    main(sys.argv[1:])
