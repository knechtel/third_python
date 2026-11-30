"""Django management command adapter for the maiOs filesystem."""

import os
import importlib
import copy
import errno
import gettext
from io import BytesIO
import sys
import zipfile
from collections import namedtuple
import maiosfs


ARCHIVE = "/python311.zip"
_active_settings_module = None
_translation_catalog_data = {}


def _open_output(path):
    # Django may leave an ext4 writer pending after a failed import or write.
    # Complete it before opening the next generated file.
    maiosfs._recover_writer()
    return open(path, "wb")


def _install_archive_translations():
    """Teach gettext to load Django catalogs stored inside python311.zip."""
    if getattr(gettext, "_maios_archive_translations", False):
        return
    original_translation = gettext.translation

    def translation(domain, localedir=None, languages=None, class_=None,
                    fallback=False):
        prefix = ARCHIVE + "/"
        if not localedir or not localedir.startswith(prefix):
            return original_translation(domain, localedir, languages,
                                         class_=class_, fallback=fallback)
        translation_class = class_ or gettext.GNUTranslations
        relative_dir = localedir[len(prefix):].rstrip("/")
        requested_languages = languages or []
        catalogs = []
        for language in requested_languages:
            for candidate in gettext._expand_lang(language):
                member = (relative_dir + "/" + candidate +
                          "/LC_MESSAGES/" + domain + ".mo")
                if member not in _translation_catalog_data:
                    try:
                        # Close the archive immediately: maiOs allows only one
                        # ext4 read handle at a time, and zipimport needs it
                        # again while importing Django's app modules.
                        with zipfile.ZipFile(ARCHIVE) as archive:
                            _translation_catalog_data[member] = archive.read(member)
                    except KeyError:
                        _translation_catalog_data[member] = None
                catalog_data = _translation_catalog_data[member]
                if catalog_data is None:
                    continue
                key = (translation_class, prefix + member)
                cached = gettext._translations.get(key)
                if cached is None:
                    cached = translation_class(BytesIO(catalog_data))
                    gettext._translations[key] = cached
                catalogs.append(copy.copy(cached))
        if not catalogs:
            if fallback:
                return gettext.NullTranslations()
            raise FileNotFoundError(errno.ENOENT,
                                    "No translation file found for domain", domain)
        result = catalogs[0]
        for catalog in catalogs[1:]:
            result.add_fallback(catalog)
        return result

    gettext.translation = translation
    gettext._maios_archive_translations = True


def _install_auth_password_list(extract=True):
    import django.contrib.auth.password_validation as password_validation

    default_path = password_validation.CommonPasswordValidator.DEFAULT_PASSWORD_LIST_PATH
    original_init = password_validation.CommonPasswordValidator.__init__
    destination_dir = os.path.join(os.getcwd(), ".maios_django_apps",
                                   "django", "contrib", "auth")
    _ensure_directory(destination_dir)
    destination = os.path.join(destination_dir, "common-passwords.txt")
    if extract:
        with zipfile.ZipFile(ARCHIVE) as archive:
            data = archive.read("django/contrib/auth/common-passwords.txt")
        with _open_output(destination) as output:
            output.write(data)

    def init(self, password_list_path=default_path):
        if password_list_path is default_path:
            with open(destination, "r", encoding="utf-8") as source:
                self.passwords = {line.strip() for line in source}
            return
        return original_init(self, password_list_path)

    password_validation.CommonPasswordValidator.__init__ = init

if not hasattr(os, "terminal_size"):
    _terminal_size_type = namedtuple("terminal_size", "columns lines")
    os.terminal_size = lambda values: _terminal_size_type(*values)
if not hasattr(os, "get_terminal_size"):
    os.get_terminal_size = lambda fd=1: os.terminal_size((80, 25))


def _ensure_directory(path):
    if path in ("", "/"):
        return
    if os.path.isdir(path):
        return
    parent = os.path.dirname(path)
    if parent and parent != path:
        _ensure_directory(parent)
    os.mkdir(path)


def _extract_template(kind):
    prefix = "django/conf/" + kind + "_template/"
    destination = "/django_" + kind + "_template"
    _ensure_directory(destination)
    with zipfile.ZipFile(ARCHIVE) as archive:
        for member in archive.namelist():
            if not member.startswith(prefix):
                continue
            relative = member[len(prefix):]
            if not relative:
                continue
            target = destination + "/" + relative.rstrip("/")
            if member.endswith("/"):
                _ensure_directory(target)
                continue
            _ensure_directory(os.path.dirname(target))
            if os.path.exists(target):
                continue
            with archive.open(member) as source, _open_output(target) as output:
                while True:
                    chunk = source.read(1024)
                    if not chunk:
                        break
                    output.write(chunk)


def _extract_debug_templates():
    """Put Django's technical error templates on ext4 for pathlib to read."""
    destination = ".maios_debug_templates"
    _ensure_directory(destination)
    prefix = "django/views/templates/"
    with zipfile.ZipFile(ARCHIVE) as archive:
        for member in archive.namelist():
            if not member.startswith(prefix):
                continue
            name = member[len(prefix):]
            if name not in (
                "csrf_403.html", "technical_404.html", "technical_500.html",
                "technical_500.txt", "default_urlconf.html", "i18n_catalog.js",
            ):
                continue
            with archive.open(member) as source, _open_output(destination + "/" + name) as output:
                while True:
                    chunk = source.read(1024)
                    if not chunk:
                        break
                    output.write(chunk)


def _extract_app_templates(force=False):
    """Expose app templates from the Python ZIP as ext4 paths for Django."""
    destination = ".maios_django_apps"
    _ensure_directory(destination)
    with zipfile.ZipFile(ARCHIVE) as archive:
        for member in archive.namelist():
            if member.endswith("/") or "/templates/" not in member:
                continue
            target = destination + "/" + member
            _ensure_directory(os.path.dirname(target))
            try:
                if not force and os.stat(target).st_size == archive.getinfo(member).file_size:
                    continue
            except OSError:
                pass
            with archive.open(member) as source, _open_output(target) as output:
                while True:
                    chunk = source.read(1024)
                    if not chunk:
                        break
                    output.write(chunk)


def _extract_admin_static(force=False):
    """Install Django admin static assets under the WSGI static root."""
    destination = ".maios_django_static"
    _ensure_directory(destination)
    prefix = "django/contrib/admin/static/"
    with zipfile.ZipFile(ARCHIVE) as archive:
        for member in archive.namelist():
            if not member.startswith(prefix) or member.endswith("/"):
                continue
            relative = member[len(prefix):]
            target = destination + "/" + relative
            _ensure_directory(os.path.dirname(target))
            try:
                if not force and os.stat(target).st_size == archive.getinfo(member).file_size:
                    continue
            except OSError:
                pass
            with archive.open(member) as source, _open_output(target) as output:
                while True:
                    chunk = source.read(1024)
                    if not chunk:
                        break
                    output.write(chunk)



def _prepare_django_resources():
    """Reuse resources extracted for this exact archive in this project."""
    marker = ".maios_django_resources"
    from _maios_resource_id import RESOURCE_ID
    signature = "1:" + RESOURCE_ID
    required = (
        ".maios_debug_templates/technical_500.html",
        ".maios_django_apps/django/contrib/auth/common-passwords.txt",
        ".maios_django_static/admin/css/base.css",
        ".maios_django_apps/django/contrib/admin/templates/admin/base.html",
    )
    try:
        with open(marker, "r") as source:
            ready = source.read() == signature
        ready = ready and all(os.path.isfile(path) for path in required)
    except OSError:
        ready = False
    if not ready:
        _extract_debug_templates()
        _extract_app_templates(force=True)
        _extract_admin_static(force=True)
    _install_auth_password_list(extract=not ready)
    if not ready:
        # A failed extraction must not leave a valid marker for the next run.
        with _open_output(marker) as output:
            output.write(signature.encode("ascii"))


def _install_app_template_loader():
    from pathlib import Path
    from django.apps import apps
    from django.forms import renderers
    from django.template import utils

    def get_app_template_dirs(dirname):
        directories = []
        archive_prefix = ARCHIVE + "/"
        for app_config in apps.get_app_configs():
            app_path = app_config.path
            if app_path.startswith(archive_prefix):
                relative = app_path[len(archive_prefix):]
                path = os.path.join(os.getcwd(), ".maios_django_apps",
                                    relative, dirname)
            else:
                path = os.path.join(app_path, dirname)
            if os.path.isdir(path):
                directories.append(Path(path))
        return tuple(directories)

    utils.get_app_template_dirs = get_app_template_dirs
    # app_directories imports the utility function by name.
    import django.template.loaders.app_directories as app_directories
    app_directories.get_app_template_dirs = get_app_template_dirs

    def forms_engine(self):
        engine = self.__dict__.get("_maios_forms_engine")
        if engine is not None:
            return engine
        forms_templates = os.path.join(
            os.getcwd(), ".maios_django_apps", "django", "forms", "templates")
        engine = self.backend({
            "APP_DIRS": True,
            "DIRS": [Path(forms_templates)],
            "NAME": "djangoforms",
            "OPTIONS": {},
        })
        self.__dict__["_maios_forms_engine"] = engine
        return engine

    renderers.EngineMixin.engine = property(forms_engine)


def _install_utc_timezone():
    from datetime import timezone as datetime_timezone
    import zoneinfo
    from django.utils import timezone as django_timezone

    def zone_info(key):
        # The maiOs image has no IANA tzdata database. Django's exception
        # reporter may resolve TIME_ZONE even when USE_TZ is disabled, so use
        # UTC for every key instead of letting ZoneInfo try the missing files.
        return datetime_timezone.utc

    zoneinfo.ZoneInfo = zone_info
    django_timezone.ZoneInfo = zone_info


def _walk(path):
    directories = []
    files = []
    for name in os.listdir(path):
        child = os.path.join(path, name)
        if os.path.isdir(child):
            directories.append(name)
        else:
            files.append(name)
    yield path, directories, files
    for name in directories:
        yield from _walk(os.path.join(path, name))


def _settings_module(arguments):
    for index, argument in enumerate(arguments[2:], start=2):
        if argument.startswith("--settings="):
            return argument.split("=", 1)[1]
        if argument == "--settings" and index + 1 < len(arguments):
            return arguments[index + 1]

    for name in os.listdir("."):
        if os.path.isdir(name) and os.path.isfile(os.path.join(name, "settings.py")):
            return name + ".settings"
    if os.path.isfile("settings.py"):
        return "settings"
    return None


def _set_settings_module(settings_module):
    global _active_settings_module
    if not settings_module:
        return
    _active_settings_module = settings_module
    sys.path.insert(0, os.getcwd())
    # The freestanding POSIX shim has no putenv(), so update its backing map.
    env_data = getattr(os.environ, "_data", None)
    if env_data is None:
        os.environ["DJANGO_SETTINGS_MODULE"] = settings_module
    else:
        env_data[os.fsencode("DJANGO_SETTINGS_MODULE")] = os.fsencode(settings_module)


def _reset_settings():
    # CPython stays alive between shell commands in maiOs, unlike the usual
    # one-command Django process. Django's app registry and imported models
    # must be rebuilt together after each management command.
    global _active_settings_module
    project_root = (_active_settings_module or "").split(".", 1)[0]
    package_roots = {"rest_framework"}
    try:
        from django.conf import settings as current_settings
        if current_settings.configured:
            for app in current_settings.INSTALLED_APPS:
                package_roots.add(app.split(".", 1)[0])
    except Exception:
        pass
    for name in list(sys.modules):
        if (name == "django" or name.startswith("django.") or
                (project_root and (name == project_root or
                                   name.startswith(project_root + "."))) or
                any(name == root or name.startswith(root + ".")
                    for root in package_roots)):
            del sys.modules[name]
    _active_settings_module = None
    env_data = getattr(os.environ, "_data", None)
    if env_data is not None:
        env_data.pop(os.fsencode("DJANGO_SETTINGS_MODULE"), None)


def _runserver(arguments):
    settings_module = None
    port = 8070
    index = 2
    while index < len(arguments):
        argument = arguments[index]
        if argument.startswith("--settings="):
            settings_module = argument.split("=", 1)[1]
        elif argument == "--settings" and index + 1 < len(arguments):
            index += 1
            settings_module = arguments[index]
        elif argument.startswith("--port="):
            port = int(argument.split("=", 1)[1])
        elif argument == "--port" and index + 1 < len(arguments):
            index += 1
            port = int(arguments[index])
        elif not argument.startswith("-"):
            port = int(argument.rsplit(":", 1)[-1])
        index += 1

    if not 1 <= port <= 65535:
        print("runserver: porta deve estar entre 1 e 65535", file=sys.stderr)
        return 1
    if settings_module is None:
        settings_module = _settings_module(arguments)
    if settings_module is None:
        print("runserver: entre no diretorio do projeto ou informe --settings", file=sys.stderr)
        return 1

    _set_settings_module(settings_module)
    from django.conf import settings
    from django.core.wsgi import get_wsgi_application
    maiosfs._startup_stage(3)

    # The maiOs POSIX shim has no real process environment. Django's normal
    # LazySettings lookup can therefore fall back to global_settings even
    # after the adapter has selected a project module. Configure Django from
    # that module directly so the project's ROOT_URLCONF and other settings
    # are active before the server accepts requests.
    try:
        project_settings = importlib.import_module(settings_module)
        global_settings = importlib.import_module("django.conf.global_settings")
        settings.configure(default_settings=global_settings)
        for name in dir(project_settings):
            if name.isupper():
                setattr(settings, name, getattr(project_settings, name))
        maiosfs._startup_stage(4)
        _install_archive_translations()
        _prepare_django_resources()
        maiosfs._startup_stage(5)
        from django.views import debug
        debug_template_path = lambda name: debug.Path(
            os.path.join(os.getcwd(), ".maios_debug_templates", name))
        debug.builtin_template_path = debug_template_path
        import django.views.csrf as csrf_view
        csrf_view.builtin_template_path = debug_template_path
        import django.views.i18n as i18n_view
        i18n_view.builtin_template_path = debug_template_path
        _install_app_template_loader()
        _install_utc_timezone()
        settings.USE_TZ = False
        settings.TIME_ZONE = "UTC"
        if not hasattr(settings, "ROOT_URLCONF"):
            raise RuntimeError("o modulo de configuracao nao define ROOT_URLCONF")
        application = get_wsgi_application()
        maiosfs._startup_stage(6)
    except Exception as error:
        import traceback
        traceback.print_exc()
        print("runserver: nao foi possivel carregar as configuracoes " +
              settings_module + ": " + str(error), file=sys.stderr)
        return 1
    if not settings.ALLOWED_HOSTS:
        settings.ALLOWED_HOSTS = ["localhost", "127.0.0.1"]
    from maios_wsgi import serve
    maiosfs._startup_stage(7)

    print("Django WSGI ouvindo na porta", port)
    serve(application, port)
    return 0


def run_cli(arguments):
    argv = list(arguments)
    if len(argv) > 1 and argv[1] == "runserver":
        maiosfs._startup_stage(2)
    _reset_settings()
    # Management commands such as migrate initialize Django's app registry
    # without passing through _runserver, so install archive-backed gettext
    # before importing any Django modules for every django-admin invocation.
    _install_archive_translations()
    if len(argv) > 1 and argv[1] == "runserver":
        return _runserver(argv)
    if len(argv) > 1 and argv[1] not in ("startproject", "startapp"):
        _set_settings_module(_settings_module(argv))
        _install_auth_password_list()

    import django.core.management.templates as templates
    from django.core.management import execute_from_command_line
    if len(argv) > 1 and argv[1] in ("startproject", "startapp"):
        kind = "project" if argv[1] == "startproject" else "app"
        _extract_template(kind)
        if not any(arg == "--template" or arg.startswith("--template=") for arg in argv):
            argv.extend(("--template", "/django_" + kind + "_template"))

        # The ext4 port exposes listdir/stat, while CPython's default walk,
        # chmod, and umask helpers assume a hosted POSIX filesystem.
        templates.os.walk = _walk
        if not hasattr(os, "chmod"):
            os.chmod = lambda path, mode: None
        if not hasattr(os, "umask"):
            os.umask = lambda mask: 0

    try:
        execute_from_command_line(argv)
    except SystemExit as error:
        code = error.code
        if code is None:
            return 0
        if isinstance(code, int):
            return code
        print(code, file=sys.stderr)
        return 1
    return 0
