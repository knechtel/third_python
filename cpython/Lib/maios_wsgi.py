"""Small WSGI adapter for Django and other WSGI applications on maiOs."""

from io import BytesIO
import os
import sys
import zipfile

import webserver

# Generated Django/DRF assets do not change during a server run.  Bound the
# cache so a large number of files cannot consume all available guest memory.
_STATIC_CACHE_LIMIT = 2 * 1024 * 1024
_STATIC_CACHE = {}
_static_cache_bytes = 0


def _cache_static(key, content):
    global _static_cache_bytes
    if len(content) > _STATIC_CACHE_LIMIT:
        return content
    while _STATIC_CACHE and _static_cache_bytes + len(content) > _STATIC_CACHE_LIMIT:
        oldest = next(iter(_STATIC_CACHE))
        _static_cache_bytes -= len(_STATIC_CACHE.pop(oldest))
    _STATIC_CACHE[key] = content
    _static_cache_bytes += len(content)
    return content


def _generated_static(relative, filename):
    key = (os.getcwd(), relative)
    if key in _STATIC_CACHE:
        return _STATIC_CACHE[key]
    if relative.startswith("rest_framework/"):
        try:
            with zipfile.ZipFile("/python311.zip") as archive:
                content = archive.read("rest_framework/static/" + relative)
        except (KeyError, OSError, zipfile.BadZipFile):
            return None
    else:
        try:
            with open(filename, "rb") as source:
                content = source.read()
        except OSError:
            return None
    return _cache_static(key, content)


def _reset_static_cache():
    global _static_cache_bytes
    _STATIC_CACHE.clear()
    _static_cache_bytes = 0


def _static_response(path, method):
    relative = path[len("/static/"):]
    parts = relative.split("/")
    if not relative or any(part in ("", ".", "..") for part in parts):
        return "404 Not Found", [("Content-Type", "text/plain")], b"Not found"
    filename = os.path.join(os.getcwd(), ".maios_django_static", *parts)
    if relative.startswith(("admin/", "rest_framework/")):
        content = _generated_static(relative, filename)
    else:
        try:
            with open(filename, "rb") as source:
                content = source.read()
        except OSError:
            content = None
    if content is None:
        return "404 Not Found", [("Content-Type", "text/plain")], b"Not found"
    extension = os.path.splitext(filename)[1].lower()
    content_type = {
        ".css": "text/css; charset=utf-8",
        ".js": "application/javascript; charset=utf-8",
        ".svg": "image/svg+xml",
        ".png": "image/png",
        ".gif": "image/gif",
        ".jpg": "image/jpeg",
        ".jpeg": "image/jpeg",
        ".ico": "image/x-icon",
        ".woff": "font/woff",
        ".woff2": "font/woff2",
        ".ttf": "font/ttf",
    }.get(extension, "application/octet-stream")
    content_length = len(content)
    if method == "HEAD":
        content = b""
    return "200 OK", [("Content-Type", content_type),
                       ("Content-Length", str(content_length))], content


def _handler(application, port):
    def handle(method, target, body):
        path, separator, query = target.partition("?")
        if path == "/favicon.ico":
            return "204 No Content", [("Content-Length", "0")], b""
        if path.startswith("/static/"):
            return _static_response(path, method)
        chunks = []
        response = {}

        def start_response(status, headers, exc_info=None):
            if exc_info is not None and "status" in response:
                raise exc_info[1].with_traceback(exc_info[2])
            response["status"] = status
            response["headers"] = list(headers)

            def write(data):
                if not isinstance(data, bytes):
                    raise TypeError("WSGI write() requires bytes")
                chunks.append(data)

            return write

        environ = {
            "REQUEST_METHOD": method,
            "SCRIPT_NAME": "",
            "PATH_INFO": path or "/",
            "QUERY_STRING": query if separator else "",
            "SERVER_NAME": "localhost",
            "SERVER_PORT": str(port),
            "SERVER_PROTOCOL": "HTTP/1.1",
            "HTTP_HOST": "localhost:" + str(port),
            "CONTENT_LENGTH": str(len(body)),
            "CONTENT_TYPE": "application/octet-stream" if body else "",
            "wsgi.version": (1, 0),
            "wsgi.url_scheme": "http",
            "wsgi.input": BytesIO(body),
            "wsgi.errors": sys.stderr,
            "wsgi.multithread": False,
            "wsgi.multiprocess": False,
            "wsgi.run_once": False,
        }
        for name, value in webserver.request_headers().items():
            key = name.lower()
            if key == "content-type":
                environ["CONTENT_TYPE"] = value
            elif key == "content-length":
                environ["CONTENT_LENGTH"] = value
            else:
                environ["HTTP_" + key.upper().replace("-", "_")] = value
        result = application(environ, start_response)
        try:
            for chunk in result:
                if not isinstance(chunk, bytes):
                    raise TypeError("WSGI application must yield bytes")
                chunks.append(chunk)
        finally:
            close = getattr(result, "close", None)
            if close is not None:
                close()
        if "status" not in response:
            raise RuntimeError("WSGI application did not call start_response")
        return response["status"], response["headers"], b"".join(chunks)

    return handle


def serve(application, port=8070):
    """Serve a WSGI application on the maiOs TCP stack."""
    _reset_static_cache()
    return webserver.serve(_handler(application, port), port)
