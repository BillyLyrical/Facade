#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "bind.h"
#include "wire.h"

typedef struct {
 PyObject_HEAD
 masque_bind_t *bind;
 PyObject *signal_cbs;
 PyObject *var_cbs;
 PyObject *var_all_cb;
 PyObject *face_crashed_cb;
 PyObject *disconnected_cb;
 PyObject *ack_cb;
 PyObject *state_cb;
 PyObject *capture_cb;
 PyObject *exc_type;
 PyObject *exc_value;
 PyObject *exc_tb;
} MasqueBind;

static PyTypeObject MasqueBind_Type;

static PyObject *marshal_value(uint8_t type, const void *val, uint16_t val_len) {
 switch (type) {
 case TAG_STRING:
  return PyUnicode_FromStringAndSize(val ? (const char *)val : "", val ? val_len : 0);
 case TAG_INT: {
  int32_t v = 0;
  if (val && val_len >= 4) memcpy(&v, val, 4);
  return PyLong_FromLong(v);
 }
 case TAG_FLOAT: {
  double v = 0.0;
  if (val && val_len >= 8) memcpy(&v, val, 8);
  return PyFloat_FromDouble(v);
 }
 case TAG_BOOL:
  return PyBool_FromLong(val && val_len >= 1 ? *(const uint8_t *)val : 0);
 default:
  Py_RETURN_NONE;
 }
}

static void signal_trampoline(masque_bind_t *b, const char *name,
 uint8_t type, const void *val, uint16_t val_len, void *ud) {
 MasqueBind *self = (MasqueBind *)ud;
 PyObject *key = PyUnicode_FromString(name);
 if (!key) return;
 PyObject *cb = PyDict_GetItem(self->signal_cbs, key);
 if (cb) {
  PyObject *pyval = marshal_value(type, val, val_len);
  PyObject *args = Py_BuildValue("(sO)", name, pyval);
  PyObject *result = PyObject_CallObject(cb, args);
  if (!result) {
   Py_XDECREF(self->exc_type);
   Py_XDECREF(self->exc_value);
   Py_XDECREF(self->exc_tb);
   PyErr_Fetch(&self->exc_type, &self->exc_value, &self->exc_tb);
   PyErr_Clear();
  } else {
   Py_DECREF(result);
  }
  Py_DECREF(args);
  Py_DECREF(pyval);
 }
 Py_DECREF(key);
}

static void var_trampoline(masque_bind_t *b, const char *name,
 uint8_t type, const void *val, uint16_t val_len, void *ud) {
 MasqueBind *self = (MasqueBind *)ud;
 PyObject *key = PyUnicode_FromString(name);
 if (!key) return;
 PyObject *cb = PyDict_GetItem(self->var_cbs, key);
 if (cb) {
  PyObject *pyval = marshal_value(type, val, val_len);
  PyObject *args = Py_BuildValue("(sO)", name, pyval);
  PyObject *result = PyObject_CallObject(cb, args);
  if (!result) {
   Py_XDECREF(self->exc_type);
   Py_XDECREF(self->exc_value);
   Py_XDECREF(self->exc_tb);
   PyErr_Fetch(&self->exc_type, &self->exc_value, &self->exc_tb);
   PyErr_Clear();
  } else {
   Py_DECREF(result);
  }
  Py_DECREF(args);
  Py_DECREF(pyval);
 }
 if (self->var_all_cb && PyCallable_Check(self->var_all_cb)) {
  PyObject *pyval = marshal_value(type, val, val_len);
  PyObject *args = Py_BuildValue("(sO)", name, pyval);
  PyObject *result = PyObject_CallObject(self->var_all_cb, args);
  if (!result) {
   if (!self->exc_type) {
    PyErr_Fetch(&self->exc_type, &self->exc_value, &self->exc_tb);
    PyErr_Clear();
   }
  } else {
   Py_DECREF(result);
  }
  Py_DECREF(args);
  Py_DECREF(pyval);
 }
 Py_DECREF(key);
}

static void face_crashed_trampoline(masque_bind_t *b, void *ud) {
 MasqueBind *self = (MasqueBind *)ud;
 if (self->face_crashed_cb && PyCallable_Check(self->face_crashed_cb)) {
  PyObject *result = PyObject_CallObject(self->face_crashed_cb, NULL);
  if (!result) {
   Py_XDECREF(self->exc_type);
   Py_XDECREF(self->exc_value);
   Py_XDECREF(self->exc_tb);
   PyErr_Fetch(&self->exc_type, &self->exc_value, &self->exc_tb);
   PyErr_Clear();
  } else {
   Py_DECREF(result);
  }
 }
}

static void disconnected_trampoline(masque_bind_t *b, void *ud) {
 MasqueBind *self = (MasqueBind *)ud;
 if (self->disconnected_cb && PyCallable_Check(self->disconnected_cb)) {
  PyObject *result = PyObject_CallObject(self->disconnected_cb, NULL);
  if (!result) {
   Py_XDECREF(self->exc_type);
   Py_XDECREF(self->exc_value);
   Py_XDECREF(self->exc_tb);
   PyErr_Fetch(&self->exc_type, &self->exc_value, &self->exc_tb);
   PyErr_Clear();
  } else {
   Py_DECREF(result);
  }
 }
}

static void ack_trampoline(masque_bind_t *b, int ok, const char *msg, void *ud) {
 MasqueBind *self = (MasqueBind *)ud;
 if (self->ack_cb && PyCallable_Check(self->ack_cb)) {
  PyObject *args = Py_BuildValue("(Oz)", ok ? Py_True : Py_False, msg);
  PyObject *result = PyObject_CallObject(self->ack_cb, args);
  if (!result) {
   Py_XDECREF(self->exc_type);
   Py_XDECREF(self->exc_value);
   Py_XDECREF(self->exc_tb);
   PyErr_Fetch(&self->exc_type, &self->exc_value, &self->exc_tb);
   PyErr_Clear();
  } else {
   Py_DECREF(result);
  }
  Py_DECREF(args);
 }
}

static void state_trampoline(masque_bind_t *b, uint8_t cmd,
 const uint8_t *payload, uint16_t len, void *ud) {
 MasqueBind *self = (MasqueBind *)ud;
 if (self->state_cb && PyCallable_Check(self->state_cb)) {
  PyObject *pydata = PyBytes_FromStringAndSize((const char *)payload, len);
  PyObject *args = Py_BuildValue("(bO)", cmd, pydata);
  PyObject *result = PyObject_CallObject(self->state_cb, args);
  if (!result) {
   Py_XDECREF(self->exc_type);
   Py_XDECREF(self->exc_value);
   Py_XDECREF(self->exc_tb);
   PyErr_Fetch(&self->exc_type, &self->exc_value, &self->exc_tb);
   PyErr_Clear();
  } else {
   Py_DECREF(result);
  }
  Py_DECREF(args);
  Py_DECREF(pydata);
 }
}

static void capture_trampoline(masque_bind_t *b, uint16_t surface_id,
 const uint8_t *png, uint32_t png_len, void *ud) {
 MasqueBind *self = (MasqueBind *)ud;
 if (self->capture_cb && PyCallable_Check(self->capture_cb)) {
  PyObject *pydata = (png && png_len > 0)
   ? PyBytes_FromStringAndSize((const char *)png, png_len)
   : PyBytes_FromStringAndSize("", 0);
   PyObject *args = Py_BuildValue("(HO)", surface_id, pydata);
  PyObject *result = PyObject_CallObject(self->capture_cb, args);
  if (!result) {
   Py_XDECREF(self->exc_type);
   Py_XDECREF(self->exc_value);
   Py_XDECREF(self->exc_tb);
   PyErr_Fetch(&self->exc_type, &self->exc_value, &self->exc_tb);
   PyErr_Clear();
  } else {
   Py_DECREF(result);
  }
  Py_DECREF(args);
  Py_DECREF(pydata);
 }
}

static int MasqueBind_init(MasqueBind *self, PyObject *args, PyObject *kwds) {
 const char *uri;
 static char *kwlist[] = {"uri", NULL};
 if (!PyArg_ParseTupleAndKeywords(args, kwds, "s", kwlist, &uri))
  return -1;
 self->bind = masque_bind_connect(uri);
 if (!self->bind) {
  PyErr_Format(PyExc_ConnectionError, "failed to connect to %s", uri);
  return -1;
 }
 self->signal_cbs = PyDict_New();
 self->var_cbs = PyDict_New();
 self->var_all_cb = NULL;
 self->face_crashed_cb = NULL;
 self->disconnected_cb = NULL;
 self->ack_cb = NULL;
 self->state_cb = NULL;
 self->capture_cb = NULL;
 self->exc_type = NULL;
 self->exc_value = NULL;
 self->exc_tb = NULL;
 return 0;
}

static void MasqueBind_dealloc(MasqueBind *self) {
 if (self->bind) masque_bind_disconnect(self->bind);
 Py_XDECREF(self->signal_cbs);
 Py_XDECREF(self->var_cbs);
 Py_XDECREF(self->var_all_cb);
 Py_XDECREF(self->face_crashed_cb);
 Py_XDECREF(self->disconnected_cb);
 Py_XDECREF(self->ack_cb);
 Py_XDECREF(self->state_cb);
 Py_XDECREF(self->capture_cb);
 Py_XDECREF(self->exc_type);
 Py_XDECREF(self->exc_value);
 Py_XDECREF(self->exc_tb);
 Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *MasqueBind_hello(MasqueBind *self, PyObject *args, PyObject *kwds) {
 const char *app_name;
 int is_admin = 0;
 static char *kwlist[] = {"app_name", "is_admin", NULL};
 if (!PyArg_ParseTupleAndKeywords(args, kwds, "s|p", kwlist, &app_name, &is_admin))
  return NULL;
 int rc = masque_bind_hello(self->bind, app_name, is_admin);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "hello failed: %s", masque_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *MasqueBind_register(MasqueBind *self, PyObject *args) {
 const char *bp;
 if (!PyArg_ParseTuple(args, "s", &bp))
  return NULL;
 int rc = masque_bind_register(self->bind, bp);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "register failed: %s", masque_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *MasqueBind_on_signal(MasqueBind *self, PyObject *args) {
 const char *name;
 PyObject *callback;
 if (!PyArg_ParseTuple(args, "sO", &name, &callback))
  return NULL;
 if (!PyCallable_Check(callback)) {
  PyErr_SetString(PyExc_TypeError, "callback must be callable");
  return NULL;
 }
 Py_INCREF(callback);
 PyDict_SetItemString(self->signal_cbs, name, callback);
 Py_DECREF(callback);
 int rc = masque_bind_on_signal(self->bind, name, signal_trampoline, self);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "on_signal failed: %s", masque_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *MasqueBind_on_var(MasqueBind *self, PyObject *args) {
 const char *name;
 PyObject *callback;
 if (!PyArg_ParseTuple(args, "sO", &name, &callback))
  return NULL;
 if (!PyCallable_Check(callback)) {
  PyErr_SetString(PyExc_TypeError, "callback must be callable");
  return NULL;
 }
 Py_INCREF(callback);
 PyDict_SetItemString(self->var_cbs, name, callback);
 Py_DECREF(callback);
 int rc = masque_bind_on_var(self->bind, name, var_trampoline, self);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "on_var failed: %s", masque_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *MasqueBind_on_var_all(MasqueBind *self, PyObject *args) {
 PyObject *callback;
 if (!PyArg_ParseTuple(args, "O", &callback))
  return NULL;
 if (!PyCallable_Check(callback)) {
  PyErr_SetString(PyExc_TypeError, "callback must be callable");
  return NULL;
 }
 Py_INCREF(callback);
 Py_XDECREF(self->var_all_cb);
 self->var_all_cb = callback;
 int rc = masque_bind_on_var_all(self->bind, var_trampoline, self);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "on_var_all failed: %s", masque_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *MasqueBind_on_face_crashed(MasqueBind *self, PyObject *args) {
 PyObject *callback;
 if (!PyArg_ParseTuple(args, "O", &callback))
  return NULL;
 if (!PyCallable_Check(callback)) {
  PyErr_SetString(PyExc_TypeError, "callback must be callable");
  return NULL;
 }
 Py_INCREF(callback);
 Py_XDECREF(self->face_crashed_cb);
 self->face_crashed_cb = callback;
 int rc = masque_bind_on_face_crashed(self->bind, face_crashed_trampoline, self);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "on_face_crashed failed: %s", masque_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *MasqueBind_on_disconnected(MasqueBind *self, PyObject *args) {
 PyObject *callback;
 if (!PyArg_ParseTuple(args, "O", &callback))
  return NULL;
 if (!PyCallable_Check(callback)) {
  PyErr_SetString(PyExc_TypeError, "callback must be callable");
  return NULL;
 }
 Py_INCREF(callback);
 Py_XDECREF(self->disconnected_cb);
 self->disconnected_cb = callback;
 int rc = masque_bind_on_disconnected(self->bind, disconnected_trampoline, self);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "on_disconnected failed: %s", masque_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *MasqueBind_on_ack(MasqueBind *self, PyObject *args) {
 PyObject *callback;
 if (!PyArg_ParseTuple(args, "O", &callback))
  return NULL;
 if (!PyCallable_Check(callback)) {
  PyErr_SetString(PyExc_TypeError, "callback must be callable");
  return NULL;
 }
 Py_INCREF(callback);
 Py_XDECREF(self->ack_cb);
 self->ack_cb = callback;
 int rc = masque_bind_on_ack(self->bind, ack_trampoline, self);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "on_ack failed: %s", masque_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *MasqueBind_on_state(MasqueBind *self, PyObject *args) {
 PyObject *callback;
 if (!PyArg_ParseTuple(args, "O", &callback))
  return NULL;
 if (!PyCallable_Check(callback)) {
  PyErr_SetString(PyExc_TypeError, "callback must be callable");
  return NULL;
 }
 Py_INCREF(callback);
 Py_XDECREF(self->state_cb);
 self->state_cb = callback;
 int rc = masque_bind_on_state(self->bind, state_trampoline, self);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "on_state failed: %s", masque_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *MasqueBind_on_capture(MasqueBind *self, PyObject *args) {
 PyObject *callback;
 if (!PyArg_ParseTuple(args, "O", &callback))
  return NULL;
 if (!PyCallable_Check(callback)) {
  PyErr_SetString(PyExc_TypeError, "callback must be callable");
  return NULL;
 }
 Py_INCREF(callback);
 Py_XDECREF(self->capture_cb);
 self->capture_cb = callback;
 int rc = masque_bind_on_capture(self->bind, capture_trampoline, self);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "on_capture failed: %s", masque_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *MasqueBind_capture_surface(MasqueBind *self, PyObject *args) {
 uint16_t surface_id;
 if (!PyArg_ParseTuple(args, "H", &surface_id))
  return NULL;
 int rc = masque_bind_capture_surface(self->bind, surface_id);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "capture_surface failed: %s", masque_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *MasqueBind_send_signal_string(MasqueBind *self, PyObject *args) {
 const char *name, *val;
 if (!PyArg_ParseTuple(args, "sz", &name, &val))
  return NULL;
 uint16_t sid = masque_bind_surface_id(self->bind);
 int rc = masque_bind_send_signal_string_to(self->bind, sid, name, val);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "send_signal_string failed: %s", masque_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *MasqueBind_send_signal_int(MasqueBind *self, PyObject *args) {
 const char *name;
 long val;
 if (!PyArg_ParseTuple(args, "sl", &name, &val))
  return NULL;
 int32_t v = (int32_t)val;
 uint16_t sid = masque_bind_surface_id(self->bind);
 int rc = masque_bind_send_signal_int_to(self->bind, sid, name, v);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "send_signal_int failed: %s", masque_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *MasqueBind_send_signal_float(MasqueBind *self, PyObject *args) {
 const char *name;
 double val;
 if (!PyArg_ParseTuple(args, "sd", &name, &val))
  return NULL;
 uint16_t sid = masque_bind_surface_id(self->bind);
 int rc = masque_bind_send_signal_float_to(self->bind, sid, name, val);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "send_signal_float failed: %s", masque_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *MasqueBind_send_signal_none(MasqueBind *self, PyObject *args) {
 const char *name;
 if (!PyArg_ParseTuple(args, "s", &name))
  return NULL;
 uint16_t sid = masque_bind_surface_id(self->bind);
 int rc = masque_bind_send_signal_none_to(self->bind, sid, name);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "send_signal_none failed: %s", masque_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *MasqueBind_send_var_string(MasqueBind *self, PyObject *args) {
 const char *name, *val;
 if (!PyArg_ParseTuple(args, "sz", &name, &val))
  return NULL;
 uint16_t sid = masque_bind_surface_id(self->bind);
 int rc = masque_bind_send_var_string_to(self->bind, sid, name, val);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "send_var_string failed: %s", masque_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *MasqueBind_send_var_int(MasqueBind *self, PyObject *args) {
 const char *name;
 long val;
 if (!PyArg_ParseTuple(args, "sl", &name, &val))
  return NULL;
 int32_t v = (int32_t)val;
 uint16_t sid = masque_bind_surface_id(self->bind);
 int rc = masque_bind_send_var_int_to(self->bind, sid, name, v);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "send_var_int failed: %s", masque_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *MasqueBind_send_var_float(MasqueBind *self, PyObject *args) {
 const char *name;
 double val;
 if (!PyArg_ParseTuple(args, "sd", &name, &val))
  return NULL;
 uint16_t sid = masque_bind_surface_id(self->bind);
 int rc = masque_bind_send_var_float_to(self->bind, sid, name, val);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "send_var_float failed: %s", masque_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *MasqueBind_send_var_bool(MasqueBind *self, PyObject *args) {
 const char *name;
 PyObject *val;
 if (!PyArg_ParseTuple(args, "sO", &name, &val))
  return NULL;
 int b = PyObject_IsTrue(val);
 uint16_t sid = masque_bind_surface_id(self->bind);
 int rc = masque_bind_send_var_bool_to(self->bind, sid, name, b);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "send_var_bool failed: %s", masque_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *MasqueBind_send_shutdown(MasqueBind *self, PyObject *Py_UNUSED(ignored)) {
 int rc = masque_bind_send_shutdown(self->bind);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "send_shutdown failed: %s", masque_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *MasqueBind_poll(MasqueBind *self, PyObject *args) {
 int timeout_ms = 16;
 if (!PyArg_ParseTuple(args, "|i", &timeout_ms))
  return NULL;
 int rc = masque_bind_poll(self->bind, timeout_ms);
 if (self->exc_type) {
  PyObject *et = self->exc_type;
  PyObject *ev = self->exc_value;
  PyObject *tb = self->exc_tb;
  self->exc_type = NULL;
  self->exc_value = NULL;
  self->exc_tb = NULL;
  PyErr_Restore(et, ev, tb);
  return NULL;
 }
 if (rc < 0) {
  PyErr_Format(PyExc_RuntimeError, "poll failed: %s", masque_bind_error_string(rc));
  return NULL;
 }
 return PyLong_FromLong(rc);
}

static PyObject *MasqueBind_drain(MasqueBind *self, PyObject *Py_UNUSED(ignored)) {
 int rc = masque_bind_drain(self->bind);
 if (self->exc_type) {
  PyObject *et = self->exc_type;
  PyObject *ev = self->exc_value;
  PyObject *tb = self->exc_tb;
  self->exc_type = NULL;
  self->exc_value = NULL;
  self->exc_tb = NULL;
  PyErr_Restore(et, ev, tb);
  return NULL;
 }
 if (rc < 0) {
  PyErr_Format(PyExc_RuntimeError, "drain failed: %s", masque_bind_error_string(rc));
  return NULL;
 }
 return PyLong_FromLong(rc);
}

static PyObject *MasqueBind_disconnect(MasqueBind *self, PyObject *Py_UNUSED(ignored)) {
 if (self->bind) {
  masque_bind_disconnect(self->bind);
  self->bind = NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *MasqueBind_get_fd(MasqueBind *self, void *closure) {
 int fd = masque_bind_fd(self->bind);
 return PyLong_FromLong(fd);
}

static PyObject *MasqueBind_get_surface_id(MasqueBind *self, void *closure) {
 uint16_t sid = masque_bind_surface_id(self->bind);
 return PyLong_FromUnsignedLong(sid);
}

static PyMethodDef MasqueBind_methods[] = {
 {"hello", (PyCFunction)MasqueBind_hello, METH_VARARGS|METH_KEYWORDS, "Send HELLO to masqued"},
 {"register", (PyCFunction)MasqueBind_register, METH_VARARGS, "Register blueprint"},
 {"on_signal", (PyCFunction)MasqueBind_on_signal, METH_VARARGS, "Register signal callback"},
 {"on_var", (PyCFunction)MasqueBind_on_var, METH_VARARGS, "Register var callback"},
 {"on_var_all", (PyCFunction)MasqueBind_on_var_all, METH_VARARGS, "Register catch-all var callback"},
 {"on_face_crashed", (PyCFunction)MasqueBind_on_face_crashed, METH_VARARGS, "Register face crashed callback"},
 {"on_disconnected", (PyCFunction)MasqueBind_on_disconnected, METH_VARARGS, "Register disconnected callback"},
 {"on_ack", (PyCFunction)MasqueBind_on_ack, METH_VARARGS, "Register ack callback"},
 {"on_state", (PyCFunction)MasqueBind_on_state, METH_VARARGS, "Register state callback"},
 {"on_capture", (PyCFunction)MasqueBind_on_capture, METH_VARARGS, "Register capture callback"},
 {"capture_surface", (PyCFunction)MasqueBind_capture_surface, METH_VARARGS, "Request surface capture"},
 {"send_signal_string", (PyCFunction)MasqueBind_send_signal_string, METH_VARARGS, "Send string signal"},
 {"send_signal_int", (PyCFunction)MasqueBind_send_signal_int, METH_VARARGS, "Send int signal"},
 {"send_signal_float", (PyCFunction)MasqueBind_send_signal_float, METH_VARARGS, "Send float signal"},
 {"send_signal_none", (PyCFunction)MasqueBind_send_signal_none, METH_VARARGS, "Send none signal"},
 {"send_var_string", (PyCFunction)MasqueBind_send_var_string, METH_VARARGS, "Send string var"},
 {"send_var_int", (PyCFunction)MasqueBind_send_var_int, METH_VARARGS, "Send int var"},
 {"send_var_float", (PyCFunction)MasqueBind_send_var_float, METH_VARARGS, "Send float var"},
 {"send_var_bool", (PyCFunction)MasqueBind_send_var_bool, METH_VARARGS, "Send bool var"},
 {"send_shutdown", (PyCFunction)MasqueBind_send_shutdown, METH_NOARGS, "Send shutdown"},
 {"poll", (PyCFunction)MasqueBind_poll, METH_VARARGS, "Poll for events (timeout_ms)"},
 {"drain", (PyCFunction)MasqueBind_drain, METH_NOARGS, "Drain all pending events"},
 {"disconnect", (PyCFunction)MasqueBind_disconnect, METH_NOARGS, "Disconnect"},
 {NULL}
};

static PyGetSetDef MasqueBind_getset[] = {
 {"fd", (getter)MasqueBind_get_fd, NULL, "File descriptor", NULL},
 {"surface_id", (getter)MasqueBind_get_surface_id, NULL, "Surface ID", NULL},
 {NULL}
};

static PyTypeObject MasqueBind_Type = {
 PyVarObject_HEAD_INIT(NULL, 0)
 .tp_name = "_masque_bind.Bind",
 .tp_basicsize = sizeof(MasqueBind),
 .tp_dealloc = (destructor)MasqueBind_dealloc,
 .tp_flags = Py_TPFLAGS_DEFAULT,
 .tp_doc = "Masque bind connection",
 .tp_methods = MasqueBind_methods,
 .tp_getset = MasqueBind_getset,
 .tp_init = (initproc)MasqueBind_init,
 .tp_new = PyType_GenericNew,
};

static PyMethodDef module_methods[] = {
 {NULL}
};

static struct PyModuleDef _masque_bind_module = {
 PyModuleDef_HEAD_INIT,
 "_masque_bind",
 "Python bindings for libmasque-bind",
 -1,
 module_methods,
 NULL, NULL, NULL, NULL
};

PyMODINIT_FUNC PyInit__masque_bind(void) {
 PyObject *m;
 if (PyType_Ready(&MasqueBind_Type) < 0)
  return NULL;
 m = PyModule_Create(&_masque_bind_module);
 if (!m)
  return NULL;
 Py_INCREF(&MasqueBind_Type);
 if (PyModule_AddObject(m, "Bind", (PyObject *)&MasqueBind_Type) < 0) {
  Py_DECREF(&MasqueBind_Type);
  Py_DECREF(m);
  return NULL;
 }
 return m;
}
