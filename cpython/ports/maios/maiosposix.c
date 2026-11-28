#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "osmodule.h"
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#include "ext4.h"

static PyTypeObject *maios_stat_result_type;

static PyStructSequence_Field maios_stat_fields[] = {
    {"st_mode", "protection bits"},
    {"st_ino", "inode number"},
    {"st_dev", "device"},
    {"st_nlink", "number of hard links"},
    {"st_uid", "user ID of owner"},
    {"st_gid", "group ID of owner"},
    {"st_size", "total size, in bytes"},
    {"st_atime", "time of last access"},
    {"st_mtime", "time of last modification"},
    {"st_ctime", "time of last status change"},
    {NULL, NULL},
};

static PyStructSequence_Desc maios_stat_desc = {
    "posix.stat_result",
    "Result from stat or lstat.",
    maios_stat_fields,
    10,
};

static int maios_stat_path(const char *path, long *mode, uint32_t *size)
{
    char saved[1024];
    char parent[1024];
    char name[64];
    const char *slash = NULL;

    if (path == NULL || !*path || !ext4_pwd(saved, sizeof(saved))) return 0;
    for (const char *p = path; *p; ++p) {
        if (*p == '\\') return 0;
        if (*p == '/') slash = p;
    }
    const char *base = slash ? slash + 1 : path;
    size_t name_len = strlen(base);
    if (!name_len || name_len >= sizeof(name)) return 0;
    memcpy(name, base, name_len + 1);

    if (!slash) {
        strcpy(parent, ".");
    } else {
        size_t parent_len = (size_t)(slash - path);
        if (parent_len == 0) strcpy(parent, "/");
        else {
            if (parent_len >= sizeof(parent)) return 0;
            memcpy(parent, path, parent_len);
            parent[parent_len] = '\0';
        }
    }
    if (!ext4_chdir(parent)) {
        (void)ext4_chdir(saved);
        return 0;
    }

    int found = 0;
    uint32_t inode;
    if (ext4_inode_number(name, &inode) && ext4_inode_size(inode, size) &&
        ext4_entry_type(name) != 2) {
        *mode = 0100000;
        found = 1;
    } else {
        ext4_entry_t entries[64];
        int count = ext4_list(entries, 64);
        for (int i = 0; i < count && i < 64; ++i) {
            if (strcmp(entries[i].name, name) == 0) {
                *mode = entries[i].directory ? 0040000 : 0100000;
                *size = 0;
                found = 1;
                break;
            }
        }
    }
    (void)ext4_chdir(saved);
    return found;
}

static PyObject *maios_stat(PyObject *self, PyObject *args, PyObject *kwargs)
{
    static char *keywords[] = {"path", "follow_symlinks", NULL};
    PyObject *path_bytes = NULL;
    const char *path;
    int follow_symlinks = 1;
    uint32_t size = 0;
    long mode = 0;
    (void)self;

    /* pathlib.Path.stat() passes follow_symlinks as a keyword. maiOs does not
       implement symbolic links, so accepting the flag is sufficient. */
    if (!PyArg_ParseTupleAndKeywords(args, kwargs, "O&|p:stat", keywords,
                                     PyUnicode_FSConverter, &path_bytes,
                                     &follow_symlinks)) {
        return NULL;
    }
    (void)follow_symlinks;
    path = PyBytes_AS_STRING(path_bytes);
    if (strcmp(path, "/") == 0 || strcmp(path, ".") == 0 || strcmp(path, "..") == 0)
        mode = 0040000;
    else (void)maios_stat_path(path, &mode, &size);
    if (mode == 0) {
        errno = ENOENT;
        PyErr_SetFromErrnoWithFilenameObject(PyExc_FileNotFoundError, path_bytes);
        Py_DECREF(path_bytes);
        return NULL;
    }
    Py_DECREF(path_bytes);

    PyObject *result = PyStructSequence_New(maios_stat_result_type);
    if (result == NULL) return NULL;
    long values[10] = {mode, 0, 0, 1, 0, 0, (long)size, 0, 0, 0};
    for (int i = 0; i < 10; ++i) {
        PyObject *value = PyLong_FromLong(values[i]);
        if (value == NULL) {
            Py_DECREF(result);
            return NULL;
        }
        PyStructSequence_SET_ITEM(result, i, value);
    }
    return result;
}

static PyObject *maios_fspath(PyObject *self, PyObject *path)
{
    (void)self;
    return PyOS_FSPath(path);
}

static PyObject *maios_urandom(PyObject *self, PyObject *arg)
{
    Py_ssize_t size = PyLong_AsSsize_t(arg);
    (void)self;
    if (size == -1 && PyErr_Occurred()) return NULL;
    if (size < 0) {
        PyErr_SetString(PyExc_ValueError, "negative argument not allowed");
        return NULL;
    }
    PyObject *result = PyBytes_FromStringAndSize(NULL, size);
    if (result == NULL) return NULL;
    unsigned char *out = (unsigned char *)PyBytes_AS_STRING(result);
    Py_ssize_t offset = 0;
    while (offset < size) {
        uint32_t word = 0;
        uint8_t ready = 0;
        for (unsigned attempt = 0; attempt < 10 && !ready; ++attempt)
            __asm__ volatile(".byte 0x0f,0xc7,0xf0; setc %1" : "=a"(word), "=m"(ready));
        if (!ready) {
            Py_DECREF(result);
            PyErr_SetString(PyExc_OSError, "hardware random source is unavailable");
            return NULL;
        }
        for (unsigned i = 0; i < sizeof(word) && offset < size; ++i, ++offset)
            out[offset] = (unsigned char)(word >> (i * 8));
    }
    return result;
}

static PyObject *maios_open(PyObject *self, PyObject *args)
{
    PyObject *path_bytes = NULL;
    const char *path;
    int flags, mode = 0666;
    (void)self;
    if (!PyArg_ParseTuple(args, "O&i|i:open", PyUnicode_FSConverter,
                          &path_bytes, &flags, &mode)) return NULL;
    path = PyBytes_AS_STRING(path_bytes);
    int fd = open(path, flags, mode);
    Py_DECREF(path_bytes);
    if (fd < 0) return PyErr_SetFromErrno(PyExc_OSError);
    return PyLong_FromLong(fd);
}

static PyObject *maios_close(PyObject *self, PyObject *arg)
{
    int fd = (int)PyLong_AsLong(arg);
    (void)self;
    if (fd == -1 && PyErr_Occurred()) return NULL;
    if (close(fd) < 0) return PyErr_SetFromErrno(PyExc_OSError);
    Py_RETURN_NONE;
}

static PyObject *maios_read(PyObject *self, PyObject *args)
{
    int fd;
    Py_ssize_t size;
    (void)self;
    if (!PyArg_ParseTuple(args, "in:read", &fd, &size)) return NULL;
    if (size < 0) { PyErr_SetString(PyExc_ValueError, "negative read length"); return NULL; }
    PyObject *result = PyBytes_FromStringAndSize(NULL, size);
    if (result == NULL) return NULL;
    ssize_t count = read(fd, PyBytes_AS_STRING(result), (size_t)size);
    if (count < 0) { Py_DECREF(result); return PyErr_SetFromErrno(PyExc_OSError); }
    if (_PyBytes_Resize(&result, count) < 0) return NULL;
    return result;
}

static PyObject *maios_write(PyObject *self, PyObject *args)
{
    int fd;
    Py_buffer buffer;
    (void)self;
    if (!PyArg_ParseTuple(args, "iy*:write", &fd, &buffer)) return NULL;
    ssize_t count = write(fd, buffer.buf, (size_t)buffer.len);
    PyBuffer_Release(&buffer);
    if (count < 0) return PyErr_SetFromErrno(PyExc_OSError);
    return PyLong_FromSsize_t(count);
}

static PyObject *maios_lseek(PyObject *self, PyObject *args)
{
    int fd, whence;
    long long offset;
    (void)self;
    if (!PyArg_ParseTuple(args, "iLi:lseek", &fd, &offset, &whence)) return NULL;
    off_t result = lseek(fd, (off_t)offset, whence);
    if (result < 0) return PyErr_SetFromErrno(PyExc_OSError);
    return PyLong_FromLongLong((long long)result);
}

static int enter_parent(const char *path, char name[64], char saved[1024])
{
    const char *slash = NULL;
    if (!path || !*path || !ext4_pwd(saved, 1024)) return 0;
    for (const char *p = path; *p; ++p) {
        if (*p == '\\') return 0;
        if (*p == '/') slash = p;
    }
    const char *base = slash ? slash + 1 : path;
    size_t length = strlen(base);
    if (!length || length >= 64) return 0;
    memcpy(name, base, length + 1);
    char parent[1024];
    if (!slash) strcpy(parent, ".");
    else {
        size_t parent_length = (size_t)(slash - path);
        if (!parent_length) strcpy(parent, "/");
        else {
            if (parent_length >= sizeof(parent)) return 0;
            memcpy(parent, path, parent_length);
            parent[parent_length] = '\0';
        }
    }
    if (!ext4_chdir(parent)) { (void)ext4_chdir(saved); return 0; }
    return 1;
}

static PyObject *maios_unlink(PyObject *self, PyObject *arg)
{
    PyObject *path_bytes = NULL;
    char name[64], saved[1024];
    (void)self;
    if (!PyUnicode_FSConverter(arg, &path_bytes)) return NULL;
    int entered = enter_parent(PyBytes_AS_STRING(path_bytes), name, saved);
    Py_DECREF(path_bytes);
    if (!entered) { PyErr_SetString(PyExc_FileNotFoundError, "maiOs path not found"); return NULL; }
    int result = ext4_unlink(name);
    (void)ext4_chdir(saved);
    if (!result) { PyErr_SetString(PyExc_OSError, "maiOs could not remove the file"); return NULL; }
    Py_RETURN_NONE;
}

static PyObject *maios_rmdir(PyObject *self, PyObject *arg)
{
    PyObject *path_bytes = NULL;
    char name[64], saved[1024];
    (void)self;
    if (!PyUnicode_FSConverter(arg, &path_bytes)) return NULL;
    int entered = enter_parent(PyBytes_AS_STRING(path_bytes), name, saved);
    Py_DECREF(path_bytes);
    if (!entered) { PyErr_SetString(PyExc_FileNotFoundError, "maiOs path not found"); return NULL; }
    int result = ext4_rmdir(name);
    (void)ext4_chdir(saved);
    if (!result) { PyErr_SetString(PyExc_OSError, "maiOs could not remove the directory"); return NULL; }
    Py_RETURN_NONE;
}

static PyObject *maios_mkdir(PyObject *self, PyObject *args)
{
    PyObject *path_bytes = NULL;
    const char *path;
    int mode = 0777;
    char name[64], saved[1024];
    (void)self;
    if (!PyArg_ParseTuple(args, "O&|i:mkdir", PyUnicode_FSConverter,
                          &path_bytes, &mode)) return NULL;
    (void)mode;
    path = PyBytes_AS_STRING(path_bytes);
    int entered = enter_parent(path, name, saved);
    Py_DECREF(path_bytes);
    if (!entered) { PyErr_SetString(PyExc_OSError, "maiOs parent directory not found"); return NULL; }
    int result = ext4_mkdir(name);
    (void)ext4_chdir(saved);
    if (!result) { PyErr_SetString(PyExc_OSError, "maiOs could not create the directory"); return NULL; }
    Py_RETURN_NONE;
}

static PyObject *maios_getcwd(PyObject *self, PyObject *args)
{
    char path[1024];
    (void)self; (void)args;
    if (!ext4_pwd(path, sizeof(path))) { PyErr_SetString(PyExc_OSError, "maiOs current directory unavailable"); return NULL; }
    return PyUnicode_FromString(path);
}

static PyObject *maios_chdir(PyObject *self, PyObject *arg)
{
    PyObject *path_bytes = NULL;
    (void)self;
    if (!PyUnicode_FSConverter(arg, &path_bytes)) return NULL;
    int ok = ext4_chdir(PyBytes_AS_STRING(path_bytes));
    Py_DECREF(path_bytes);
    if (!ok) { PyErr_SetString(PyExc_FileNotFoundError, "maiOs directory not found"); return NULL; }
    Py_RETURN_NONE;
}

static PyObject *maios_access(PyObject *self, PyObject *args)
{
    PyObject *path_bytes = NULL;
    const char *path;
    int mode = 0;
    long file_mode = 0;
    uint32_t size = 0;
    (void)self;
    if (!PyArg_ParseTuple(args, "O&i:access", PyUnicode_FSConverter,
                          &path_bytes, &mode)) return NULL;
    path = PyBytes_AS_STRING(path_bytes);
    int exists = maios_stat_path(path, &file_mode, &size);
    Py_DECREF(path_bytes);
    if (!exists || ((mode & 1) && !(file_mode & 0111))) Py_RETURN_FALSE;
    Py_RETURN_TRUE;
}

static PyObject *maios_listdir(PyObject *self, PyObject *args)
{
    PyObject *path_obj = NULL, *path_bytes = NULL, *result;
    char saved[1024];
    (void)self;
    if (!PyArg_ParseTuple(args, "|O:listdir", &path_obj)) return NULL;
    if (!ext4_pwd(saved, sizeof(saved))) { PyErr_SetString(PyExc_OSError, "maiOs current directory unavailable"); return NULL; }
    if (path_obj != NULL) {
        if (!PyUnicode_FSConverter(path_obj, &path_bytes)) return NULL;
        if (!ext4_chdir(PyBytes_AS_STRING(path_bytes))) {
            Py_DECREF(path_bytes); (void)ext4_chdir(saved);
            PyErr_SetString(PyExc_FileNotFoundError, "maiOs directory not found"); return NULL;
        }
        Py_DECREF(path_bytes);
    }
    ext4_entry_t entries[64];
    size_t count = ext4_list(entries, 64);
    (void)ext4_chdir(saved);
    if (count > 64) count = 64;
    result = PyList_New((Py_ssize_t)count);
    if (result == NULL) return NULL;
    for (size_t i = 0; i < count; ++i) {
        PyObject *name = PyUnicode_DecodeFSDefault(entries[i].name);
        if (name == NULL) { Py_DECREF(result); return NULL; }
        PyList_SET_ITEM(result, (Py_ssize_t)i, name);
    }
    return result;
}

static PyMethodDef maiosposix_methods[] = {
    {"stat", (PyCFunction)(void(*)(void))maios_stat, METH_VARARGS | METH_KEYWORDS,
     "Return basic file status for an ext4 path."},
    {"lstat", (PyCFunction)(void(*)(void))maios_stat, METH_VARARGS | METH_KEYWORDS,
     "Return basic file status for an ext4 path."},
    {"fspath", maios_fspath, METH_O, "Return a filesystem path representation."},
    {"urandom", maios_urandom, METH_O, "Return bytes from the x86 hardware random source."},
    {"open", maios_open, METH_VARARGS, "Open a file in the ext4 filesystem."},
    {"close", maios_close, METH_O, "Close a file descriptor."},
    {"read", maios_read, METH_VARARGS, "Read bytes from a file descriptor."},
    {"write", maios_write, METH_VARARGS, "Write bytes to a file descriptor."},
    {"lseek", maios_lseek, METH_VARARGS, "Move a file descriptor position."},
    {"unlink", maios_unlink, METH_O, "Remove a file."},
    {"remove", maios_unlink, METH_O, "Remove a file."},
    {"rmdir", maios_rmdir, METH_O, "Remove an empty directory."},
    {"mkdir", maios_mkdir, METH_VARARGS, "Create a directory."},
    {"getcwd", maios_getcwd, METH_NOARGS, "Return the current directory."},
    {"chdir", maios_chdir, METH_O, "Change the current directory."},
    {"listdir", maios_listdir, METH_VARARGS, "List a directory."},
    {"access", maios_access, METH_VARARGS, "Check whether a filesystem path exists."},
    {NULL, NULL, 0, NULL},
};

static struct PyModuleDef maiosposix_module = {
    PyModuleDef_HEAD_INIT,
    .m_name = "posix",
    .m_doc = "Minimal POSIX compatibility for maiOs.",
    .m_size = -1,
    .m_methods = maiosposix_methods,
};

PyMODINIT_FUNC PyInit_posix(void)
{
    PyObject *module = PyModule_Create(&maiosposix_module);
    PyObject *empty_environ = PyDict_New();
    if (module == NULL) return NULL;
    if (empty_environ == NULL || PyModule_AddObject(module, "environ", empty_environ) < 0) {
        Py_XDECREF(empty_environ);
        Py_DECREF(module);
        return NULL;
    }
    maios_stat_result_type = PyStructSequence_NewType(&maios_stat_desc);
    if (maios_stat_result_type == NULL ||
        PyModule_AddObject(module, "stat_result", (PyObject *)maios_stat_result_type) < 0) {
        Py_XDECREF((PyObject *)maios_stat_result_type);
        Py_DECREF(module);
        return NULL;
    }
    if (PyModule_AddStringConstant(module, "name", "posix") < 0 ||
        PyModule_AddStringConstant(module, "sep", "/") < 0 ||
        PyModule_AddStringConstant(module, "pathsep", ":") < 0 ||
        PyModule_AddObject(module, "_have_functions", PyTuple_New(0)) < 0 ||
        PyModule_AddIntConstant(module, "O_RDONLY", 0) < 0 ||
        PyModule_AddIntConstant(module, "O_WRONLY", 1) < 0 ||
        PyModule_AddIntConstant(module, "O_RDWR", 2) < 0 ||
        PyModule_AddIntConstant(module, "O_CREAT", 0100) < 0 ||
        PyModule_AddIntConstant(module, "O_EXCL", 0200) < 0 ||
        PyModule_AddIntConstant(module, "O_TRUNC", 01000) < 0 ||
        PyModule_AddIntConstant(module, "O_APPEND", 02000) < 0 ||
        PyModule_AddIntConstant(module, "O_NONBLOCK", 04000) < 0 ||
        PyModule_AddIntConstant(module, "O_NOFOLLOW", 0400000) < 0 ||
        PyModule_AddIntConstant(module, "O_CLOEXEC", 02000000) < 0 ||
        PyModule_AddIntConstant(module, "O_BINARY", 0) < 0 ||
        PyModule_AddIntConstant(module, "F_OK", 0) < 0 ||
        PyModule_AddIntConstant(module, "R_OK", 4) < 0 ||
        PyModule_AddIntConstant(module, "W_OK", 2) < 0 ||
        PyModule_AddIntConstant(module, "X_OK", 1) < 0 ||
        PyModule_AddIntConstant(module, "TMP_MAX", 10000) < 0) {
        Py_DECREF(module);
        return NULL;
    }
    return module;
}
