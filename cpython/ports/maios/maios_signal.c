#define PY_SSIZE_T_CLEAN
#include <Python.h>

static PyObject *signal_signal(PyObject *self, PyObject *args)
{
    int number;
    PyObject *handler;
    (void)self;
    if (!PyArg_ParseTuple(args, "iO:signal", &number, &handler)) return NULL;
    if (number < 1 || number > 31) {
        PyErr_SetString(PyExc_ValueError, "signal number outside supported range");
        return NULL;
    }
    if (!PyLong_Check(handler) && !PyCallable_Check(handler)) {
        PyErr_SetString(PyExc_TypeError, "signal handler must be SIG_DFL, SIG_IGN, or callable");
        return NULL;
    }
    return PyLong_FromLong(0);  /* Signals are not delivered by the maiOs kernel. */
}

static PyObject *signal_getsignal(PyObject *self, PyObject *arg)
{
    long number = PyLong_AsLong(arg);
    (void)self;
    if (number == -1 && PyErr_Occurred()) return NULL;
    if (number < 1 || number > 31) {
        PyErr_SetString(PyExc_ValueError, "signal number outside supported range");
        return NULL;
    }
    return PyLong_FromLong(0);
}

static PyMethodDef methods[] = {
    {"signal", signal_signal, METH_VARARGS, "Install a no-op signal handler."},
    {"getsignal", signal_getsignal, METH_O, "Return the default signal handler."},
    {NULL, NULL, 0, NULL},
};

static struct PyModuleDef module = {
    PyModuleDef_HEAD_INIT,
    .m_name = "_signal",
    .m_doc = "maiOs signal compatibility; POSIX signal delivery is unavailable.",
    .m_size = -1,
    .m_methods = methods,
};

PyMODINIT_FUNC PyInit__signal(void)
{
    PyObject *result = PyModule_Create(&module);
    if (result == NULL) return NULL;
    if (PyModule_AddIntConstant(result, "SIG_DFL", 0) < 0 ||
        PyModule_AddIntConstant(result, "SIG_IGN", 1) < 0 ||
        PyModule_AddIntConstant(result, "SIGINT", 2) < 0 ||
        PyModule_AddIntConstant(result, "SIGQUIT", 3) < 0 ||
        PyModule_AddIntConstant(result, "SIGILL", 4) < 0 ||
        PyModule_AddIntConstant(result, "SIGTRAP", 5) < 0 ||
        PyModule_AddIntConstant(result, "SIGABRT", 6) < 0 ||
        PyModule_AddIntConstant(result, "SIGBUS", 7) < 0 ||
        PyModule_AddIntConstant(result, "SIGFPE", 8) < 0 ||
        PyModule_AddIntConstant(result, "SIGKILL", 9) < 0 ||
        PyModule_AddIntConstant(result, "SIGUSR1", 10) < 0 ||
        PyModule_AddIntConstant(result, "SIGSEGV", 11) < 0 ||
        PyModule_AddIntConstant(result, "SIGUSR2", 12) < 0 ||
        PyModule_AddIntConstant(result, "SIGPIPE", 13) < 0 ||
        PyModule_AddIntConstant(result, "SIGALRM", 14) < 0 ||
        PyModule_AddIntConstant(result, "SIGTERM", 15) < 0 ||
        PyModule_AddIntConstant(result, "SIGCHLD", 17) < 0 ||
        PyModule_AddIntConstant(result, "SIGCONT", 18) < 0 ||
        PyModule_AddIntConstant(result, "SIGSTOP", 19) < 0 ||
        PyModule_AddIntConstant(result, "SIGTSTP", 20) < 0 ||
        PyModule_AddIntConstant(result, "SIGTTIN", 21) < 0 ||
        PyModule_AddIntConstant(result, "SIGTTOU", 22) < 0 ||
        PyModule_AddIntConstant(result, "SIGURG", 23) < 0 ||
        PyModule_AddIntConstant(result, "SIGXCPU", 24) < 0 ||
        PyModule_AddIntConstant(result, "SIGXFSZ", 25) < 0 ||
        PyModule_AddIntConstant(result, "SIGVTALRM", 26) < 0 ||
        PyModule_AddIntConstant(result, "SIGPROF", 27) < 0 ||
        PyModule_AddIntConstant(result, "SIGWINCH", 28) < 0 ||
        PyModule_AddIntConstant(result, "SIGIO", 29) < 0 ||
        PyModule_AddIntConstant(result, "SIGSYS", 31) < 0 ||
        PyModule_AddIntConstant(result, "NSIG", 32) < 0) {
        Py_DECREF(result);
        return NULL;
    }
    return result;
}
