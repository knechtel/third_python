"""Minimal select compatibility for maiOs.

The kernel has no file descriptor readiness API yet.  This module keeps the
standard selectors and subprocess modules importable and reports the missing
operation if an application asks to wait on descriptors.
"""

PIPE_BUF = 512


def select(rlist, wlist, xlist, timeout=None):
    raise OSError("maiOs does not support descriptor readiness polling")
