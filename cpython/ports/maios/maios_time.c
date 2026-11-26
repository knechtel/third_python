#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include <stdint.h>
#include <time.h>

static PyTypeObject *time_struct_type;
static PyStructSequence_Field time_struct_fields[] = {
    {"tm_year", "year, for example 1993"},
    {"tm_mon", "month range [1, 12]"},
    {"tm_mday", "day of month range [1, 31]"},
    {"tm_hour", "hours range [0, 23]"},
    {"tm_min", "minutes range [0, 59]"},
    {"tm_sec", "seconds range [0, 61]"},
    {"tm_wday", "week day range [0, 6], Monday is 0"},
    {"tm_yday", "year day range [1, 366]"},
    {"tm_isdst", "daylight savings flag"},
    {"tm_zone", "time zone name"},
    {"tm_gmtoff", "offset east of UTC in seconds"},
    {NULL, NULL},
};
static PyStructSequence_Desc time_struct_desc = {
    "time.struct_time", "Time tuple", time_struct_fields, 9
};

static int get_clock(clockid_t id, struct timespec *ts)
{
    if (clock_gettime(id, ts) == 0) return 0;
    PyErr_SetString(PyExc_OSError, "maiOs clock is unavailable");
    return -1;
}

static PyObject *clock_seconds(clockid_t id)
{
    struct timespec ts;
    if (get_clock(id, &ts) < 0) return NULL;
    return PyFloat_FromDouble((double)ts.tv_sec + (double)ts.tv_nsec / 1e9);
}

static PyObject *clock_nanoseconds(clockid_t id)
{
    struct timespec ts;
    if (get_clock(id, &ts) < 0) return NULL;
    return PyLong_FromLongLong((int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec);
}

static PyObject *time_time(PyObject *self, PyObject *args)
{ (void)self; (void)args; return clock_seconds(CLOCK_REALTIME); }
static PyObject *time_time_ns(PyObject *self, PyObject *args)
{ (void)self; (void)args; return clock_nanoseconds(CLOCK_REALTIME); }
static PyObject *time_monotonic(PyObject *self, PyObject *args)
{ (void)self; (void)args; return clock_seconds(CLOCK_MONOTONIC); }
static PyObject *time_monotonic_ns(PyObject *self, PyObject *args)
{ (void)self; (void)args; return clock_nanoseconds(CLOCK_MONOTONIC); }
static PyObject *time_perf_counter(PyObject *self, PyObject *args)
{ (void)self; (void)args; return clock_seconds(CLOCK_MONOTONIC); }
static PyObject *time_perf_counter_ns(PyObject *self, PyObject *args)
{ (void)self; (void)args; return clock_nanoseconds(CLOCK_MONOTONIC); }

static PyObject *time_process_time(PyObject *self, PyObject *args)
{
    (void)self; (void)args;
    return PyFloat_FromDouble((double)clock() / CLOCKS_PER_SEC);
}

static PyObject *time_process_time_ns(PyObject *self, PyObject *args)
{
    (void)self; (void)args;
    return PyLong_FromLongLong((int64_t)clock() * 1000000LL);
}

static PyObject *time_tuple(PyObject *args, int local)
{
    double value;
    if (!PyArg_ParseTuple(args, "|d", &value)) return NULL;
    if (PyTuple_GET_SIZE(args) == 0) {
        struct timespec now;
        if (get_clock(CLOCK_REALTIME, &now) < 0) return NULL;
        value = now.tv_sec;
    }
    if (value < 0 || value > INT32_MAX) {
        PyErr_SetString(PyExc_OverflowError, "timestamp out of range for maiOs");
        return NULL;
    }
    time_t seconds = (time_t)value;
    struct tm result;
    struct tm *converted = local ? localtime_r(&seconds, &result) : gmtime_r(&seconds, &result);
    if (converted == NULL) {
        PyErr_SetString(PyExc_OSError, "timestamp conversion failed");
        return NULL;
    }
    PyObject *tuple = PyStructSequence_New(time_struct_type);
    if (tuple == NULL) return NULL;
    long fields[9] = {result.tm_year + 1900, result.tm_mon + 1, result.tm_mday,
                      result.tm_hour, result.tm_min, result.tm_sec, result.tm_wday,
                      result.tm_yday + 1, result.tm_isdst};
    for (int i = 0; i < 9; ++i) {
        PyObject *item = PyLong_FromLong(fields[i]);
        if (item == NULL) { Py_DECREF(tuple); return NULL; }
        PyStructSequence_SET_ITEM(tuple, i, item);
    }
    PyStructSequence_SET_ITEM(tuple, 9, PyUnicode_FromString("UTC"));
    PyStructSequence_SET_ITEM(tuple, 10, PyLong_FromLong(0));
    return tuple;
}

static PyObject *time_gmtime(PyObject *self, PyObject *args)
{ (void)self; return time_tuple(args, 0); }
static PyObject *time_localtime(PyObject *self, PyObject *args)
{ (void)self; return time_tuple(args, 1); }

static PyObject *time_sleep(PyObject *self, PyObject *args)
{
    double seconds;
    (void)self;
    if (!PyArg_ParseTuple(args, "d:sleep", &seconds)) return NULL;
    if (seconds < 0) {
        PyErr_SetString(PyExc_ValueError, "sleep length must be non-negative");
        return NULL;
    }
    struct timespec start, now;
    if (get_clock(CLOCK_MONOTONIC, &start) < 0) return NULL;
    do {
        if (get_clock(CLOCK_MONOTONIC, &now) < 0) return NULL;
    } while ((double)(now.tv_sec - start.tv_sec) +
             (double)(now.tv_nsec - start.tv_nsec) / 1e9 < seconds);
    Py_RETURN_NONE;
}

static PyMethodDef time_methods[] = {
    {"time", time_time, METH_NOARGS, "Return the current time in seconds since the epoch."},
    {"time_ns", time_time_ns, METH_NOARGS, "Return the current time in nanoseconds."},
    {"localtime", time_localtime, METH_VARARGS, "Convert seconds since the epoch to local time."},
    {"gmtime", time_gmtime, METH_VARARGS, "Convert seconds since the epoch to UTC."},
    {"sleep", time_sleep, METH_VARARGS, "Sleep for the given number of seconds."},
    {"monotonic", time_monotonic, METH_NOARGS, "Return a monotonic clock in seconds."},
    {"monotonic_ns", time_monotonic_ns, METH_NOARGS, "Return a monotonic clock in nanoseconds."},
    {"perf_counter", time_perf_counter, METH_NOARGS, "Return a high-resolution monotonic clock."},
    {"perf_counter_ns", time_perf_counter_ns, METH_NOARGS, "Return a high-resolution monotonic clock in nanoseconds."},
    {"process_time", time_process_time, METH_NOARGS, "Return process CPU time."},
    {"process_time_ns", time_process_time_ns, METH_NOARGS, "Return process CPU time in nanoseconds."},
    {NULL, NULL, 0, NULL},
};

static struct PyModuleDef time_module = {
    PyModuleDef_HEAD_INIT,
    .m_name = "time",
    .m_doc = "maiOs wall and monotonic clocks.",
    .m_size = -1,
    .m_methods = time_methods,
};

PyMODINIT_FUNC PyInit_time(void)
{
    PyObject *module = PyModule_Create(&time_module);
    if (module == NULL) return NULL;
    time_struct_type = PyStructSequence_NewType(&time_struct_desc);
    if (time_struct_type == NULL ||
        PyModule_AddObject(module, "struct_time", (PyObject *)time_struct_type) < 0 ||
        PyModule_AddIntConstant(module, "_STRUCT_TM_ITEMS", 9) < 0 ||
        PyModule_AddIntConstant(module, "timezone", 0) < 0 ||
        PyModule_AddIntConstant(module, "altzone", 0) < 0 ||
        PyModule_AddIntConstant(module, "daylight", 0) < 0 ||
        PyModule_AddObject(module, "tzname", Py_BuildValue("(ss)", "UTC", "UTC")) < 0) {
        Py_XDECREF((PyObject *)time_struct_type);
        Py_DECREF(module);
        return NULL;
    }
    return module;
}
