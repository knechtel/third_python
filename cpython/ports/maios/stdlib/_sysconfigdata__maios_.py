"""Minimal sysconfig data for the freestanding maiOs target."""

build_time_vars = {
    "ABIFLAGS": "",
    "VERSION": "3.11",
    "py_version": "3.11.18",
    "py_version_short": "3.11",
    "py_version_nodot": "311",
    "prefix": "/",
    "exec_prefix": "/",
    "BINDIR": "/",
    "LIBDIR": "/",
    "LIBDEST": "/python311.zip",
    "BINLIBDEST": "/python311.zip",
    "TZPATH": "",
    "SOABI": "maios",
    "EXT_SUFFIX": ".so",
    "MULTIARCH": "x86_64-pc-maios",
    "CC": "gcc -m64",
    "CFLAGS": "-ffreestanding -fno-pie -m64 -mno-red-zone",
}
