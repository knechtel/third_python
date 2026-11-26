"""Import-time socket compatibility for the maiOs WSGI port.

TCP serving is provided by the kernel-backed ``webserver`` module.  The OS
does not expose general-purpose sockets to Python yet, so operations through
this compatibility module fail explicitly.
"""

import errno

error = OSError
timeout = TimeoutError
has_ipv6 = False

AF_UNSPEC = 0
AF_UNIX = 1
AF_INET = 2
AF_INET6 = 10
SOCK_STREAM = 1
SOCK_DGRAM = 2
SOCK_RAW = 3
SOL_SOCKET = 1
SO_REUSEADDR = 2
SO_REUSEPORT = 15
SO_BROADCAST = 6
SO_ERROR = 4
IPPROTO_IP = 0
IPPROTO_TCP = 6
IPPROTO_UDP = 17
IPPROTO_IPV6 = 41
TCP_NODELAY = 1
IPV6_V6ONLY = 26
AI_PASSIVE = 1
AI_CANONNAME = 2
AI_NUMERICHOST = 4
AI_NUMERICSERV = 1024
SHUT_RD = 0
SHUT_WR = 1
SHUT_RDWR = 2
MSG_PEEK = 2
MSG_DONTWAIT = 64
_GLOBAL_DEFAULT_TIMEOUT = object()


class socket:
    def __init__(self, family=AF_INET, type=SOCK_STREAM, proto=0, fileno=None):
        self.family = family
        self.type = type
        self.proto = proto
        self._closed = False
        if fileno is not None:
            raise OSError(errno.ENOSYS, "maiOs socket descriptors are unavailable")

    def _unsupported(self, *args, **kwargs):
        raise OSError(errno.ENOSYS, "use webserver.serve() for maiOs TCP serving")

    bind = listen = accept = connect = connect_ex = send = sendall = recv = _unsupported
    recv_into = recvfrom = recvfrom_into = sendto = sendmsg = recvmsg = _unsupported
    getsockname = getpeername = getsockopt = setsockopt = shutdown = _unsupported

    def fileno(self):
        return -1

    def close(self):
        self._closed = True

    def detach(self):
        self.close()
        return -1

    def setblocking(self, flag):
        return None

    def settimeout(self, value):
        return None

    def gettimeout(self):
        return None

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()


SocketType = socket


def gethostname():
    return "maios"


def getfqdn(name=""):
    return name or gethostname()


def getdefaulttimeout():
    return None


def setdefaulttimeout(value):
    return None


def getaddrinfo(host, port, family=0, type=0, proto=0, flags=0):
    return [(family or AF_INET, type or SOCK_STREAM, proto or IPPROTO_TCP, "", (host, port))]


def getnameinfo(sockaddr, flags):
    return str(sockaddr[0]), str(sockaddr[1])


def gethostbyname(name):
    if name in ("localhost", "maios"):
        return "127.0.0.1"
    raise OSError(errno.ENOSYS, "DNS lookup is unavailable")


def gethostbyname_ex(name):
    address = gethostbyname(name)
    return name, [], [address]


def gethostbyaddr(address):
    return address, [], [address]


def socketpair(*args, **kwargs):
    raise OSError(errno.ENOSYS, "maiOs socket pairs are unavailable")


def inet_aton(address):
    parts = [int(part) for part in address.split(".")]
    if len(parts) != 4 or any(part < 0 or part > 255 for part in parts):
        raise OSError("illegal IP address string passed to inet_aton")
    return bytes(parts)


def inet_ntoa(packed):
    if len(packed) != 4:
        raise OSError("packed IP wrong length for inet_ntoa")
    return ".".join(str(part) for part in packed)


def htons(value):
    return ((value & 255) << 8) | ((value >> 8) & 255)


ntohs = htonl = ntohl = htons


__all__ = [name for name in globals() if not name.startswith("_")]
