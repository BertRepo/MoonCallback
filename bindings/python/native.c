#include <Python.h>
#include "mooncallback.h"

#if MOONCALLBACK_ABI_VERSION != 2
#error Expected MoonCallback ABI v2
#endif

#define HANDLE "mooncallback.context"

static void destroy(PyObject *capsule) {
    mooncallback_context *q = PyCapsule_GetPointer(capsule, HANDLE);
    mooncallback_release(q);
}

static PyObject *create_queue(PyObject *self, PyObject *args) {
    Py_ssize_t items, bytes, limit;
    if (!PyArg_ParseTuple(args, "nnn", &items, &bytes, &limit))
        return NULL;
    if (items <= 0 || bytes <= 0 || limit <= 0) {
        PyErr_SetString(PyExc_ValueError, "queue limits must be positive");
        return NULL;
    }
    mooncallback_context *q = mooncallback_create(items, bytes, limit);
    if (!q)
        return PyErr_NoMemory();
    PyObject *capsule = PyCapsule_New(q, HANDLE, destroy);
    if (!capsule)
        mooncallback_release(q);
    return capsule;
}

static PyObject *post(PyObject *self, PyObject *args) {
    PyObject *capsule, *payload;
    unsigned int id, generation;
    Py_ssize_t len;
    char *data;
    if (!PyArg_ParseTuple(args, "OIIO", &capsule, &id, &generation, &payload) ||
        PyBytes_AsStringAndSize(payload, &data, &len) < 0)
        return NULL;
    mooncallback_context *q = PyCapsule_GetPointer(capsule, HANDLE);
    if (!q)
        return NULL;
    /* args keeps both the capsule and immutable bytes alive without the GIL. */
    mooncallback_result result;
    Py_BEGIN_ALLOW_THREADS
    result = mooncallback_post(q, id, generation, data, len);
    Py_END_ALLOW_THREADS
    return PyLong_FromLong(result);
}

static PyObject *get_event(PyObject *self, PyObject *args) {
    PyObject *capsule;
    int timeout, status;
    if (!PyArg_ParseTuple(args, "Oi", &capsule, &timeout))
        return NULL;
    mooncallback_context *q = PyCapsule_GetPointer(capsule, HANDLE);
    if (!q)
        return NULL;
    mooncallback_event *event = NULL;
    /* Give the main thread opportunities to process Ctrl+C while idle. */
    do {
        Py_BEGIN_ALLOW_THREADS
        status = mooncallback_wait_status(q, timeout < 0 ? 100 : timeout);
        Py_END_ALLOW_THREADS
        if (PyErr_CheckSignals() < 0)
            return NULL;
    } while (timeout < 0 && status == 0);
    if (status == 1)
        event = mooncallback_pop(q);
    if (status == -1)
        Py_RETURN_NONE;
    if (!event) {
        if (!status)
            PyErr_SetString(PyExc_TimeoutError, "queue wait timed out");
        else
            PyErr_SetString(PyExc_OSError, "queue wait failed");
        return NULL;
    }
    PyObject *data = PyBytes_FromStringAndSize((const char *)mooncallback_event_data(event),
                                               (Py_ssize_t)mooncallback_event_length(event));
    PyObject *result = data ? Py_BuildValue("(IIO)", mooncallback_event_id(event),
                                            mooncallback_event_generation(event), data) : NULL;
    Py_XDECREF(data);
    mooncallback_event_free(event);
    return result;
}

static PyObject *close_queue(PyObject *self, PyObject *capsule) {
    mooncallback_context *q = PyCapsule_GetPointer(capsule, HANDLE);
    if (!q)
        return NULL;
    mooncallback_close(q);
    Py_RETURN_NONE;
}

static PyMethodDef methods[] = {
    {"create", create_queue, METH_VARARGS, NULL},
    {"post", post, METH_VARARGS, NULL},
    {"get", get_event, METH_VARARGS, NULL},
    {"close", close_queue, METH_O, NULL},
    {NULL, NULL, 0, NULL}
};

static struct PyModuleDef module = {
    PyModuleDef_HEAD_INIT, "_mooncallback", NULL, 0, methods
};

PyMODINIT_FUNC PyInit__mooncallback(void) {
    PyObject *m = PyModule_Create(&module);
    if (!m)
        return NULL;
#define ADD(name) PyModule_AddIntConstant(m, #name, MOONCALLBACK_##name)
    if (ADD(ABI_VERSION) || ADD(ACCEPTED) || ADD(FULL) || ADD(OVERSIZE) ||
        ADD(CLOSED) || ADD(NOMEM)) {
        Py_DECREF(m);
        return NULL;
    }
    return m;
}
