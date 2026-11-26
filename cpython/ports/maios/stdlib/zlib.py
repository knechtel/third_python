"""Small zlib compatibility layer for maiOs.

The kernel image does not include a compression library.  Django's signing
code can still run without compression: compress() leaves data unchanged, so
callers only select it when the result would be smaller (which it never is).
"""

error = RuntimeError
MAX_WBITS = 15
DEFLATED = 8
DEF_MEM_LEVEL = 8
Z_DEFAULT_COMPRESSION = -1
Z_DEFAULT_STRATEGY = 0
Z_FINISH = 4
Z_SYNC_FLUSH = 2
Z_FULL_FLUSH = 3
Z_NO_FLUSH = 0
Z_BEST_SPEED = 1
Z_BEST_COMPRESSION = 9
Z_FILTERED = 1
Z_HUFFMAN_ONLY = 2
Z_RLE = 3
Z_FIXED = 4
Z_OK = 0
Z_STREAM_END = 1
ZLIB_VERSION = "unavailable"
ZLIB_RUNTIME_VERSION = "unavailable"


def compress(data, level=Z_DEFAULT_COMPRESSION):
    return bytes(data)


def decompress(data, wbits=MAX_WBITS, bufsize=16384):
    data = bytes(data)
    if data.startswith(b"\x78"):
        raise error("zlib decompression is unavailable on maiOs")
    return data


def crc32(data, value=0):
    crc = value ^ 0xFFFFFFFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = (crc >> 1) ^ (0xEDB88320 if crc & 1 else 0)
    return (crc ^ 0xFFFFFFFF) & 0xFFFFFFFF


def adler32(data, value=1):
    a = value & 0xFFFF
    b = (value >> 16) & 0xFFFF
    for byte in data:
        a = (a + byte) % 65521
        b = (b + a) % 65521
    return (b << 16) | a


class _PassthroughCompressor:
    def compress(self, data):
        return bytes(data)

    def flush(self, mode=Z_FINISH):
        return b""


class _PassthroughDecompressor:
    eof = True
    unused_data = b""
    unconsumed_tail = b""

    def decompress(self, data, max_length=0):
        return bytes(data)

    def flush(self, length=16384):
        return b""


def compressobj(level=Z_DEFAULT_COMPRESSION, method=DEFLATED, wbits=MAX_WBITS,
                memLevel=DEF_MEM_LEVEL, strategy=Z_DEFAULT_STRATEGY, zdict=None):
    return _PassthroughCompressor()


def decompressobj(wbits=MAX_WBITS, zdict=None):
    return _PassthroughDecompressor()
