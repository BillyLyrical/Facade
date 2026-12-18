#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include "bind.h"
#include "wire.h"

typedef struct {
 PyObject_HEAD
 facade_bind_t *bind;
 PyObject *signal_cbs;
 PyObject *var_cbs;
 PyObject *var_all_cb;
 PyObject *face_crashed_cb;
 PyObject *disconnected_cb;
 PyObject *ack_cb;
 PyObject *state_cb;
 PyObject *capture_cb;
 PyObject *surface_closed_cb;
 PyObject *surface_ready_cb;
 PyObject *exc_type;
 PyObject *exc_value;
 PyObject *exc_tb;
} FacadeBind;

static PyTypeObject FacadeBind_Type;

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

 static void signal_trampoline(facade_bind_t *b, uint16_t surface_id,
 const char *name, uint8_t type, const void *val,
 uint16_t val_len, void *ud) {
 FacadeBind *self = (FacadeBind *)ud;
 PyObject *key = PyUnicode_FromString(name);
 if (!key) return;
 PyObject *cb = PyDict_GetItem(self->signal_cbs, key);
 if (cb) {
  PyObject *pyval = marshal_value(type, val, val_len);
  PyObject *args = Py_BuildValue("(HsO)", surface_id, name, pyval);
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

static void var_trampoline(facade_bind_t *b, uint16_t surface_id,
 const char *name, uint8_t type, const void *val,
 uint16_t val_len, void *ud) {
 FacadeBind *self = (FacadeBind *)ud;
 PyObject *key = PyUnicode_FromString(name);
 if (!key) return;
 PyObject *cb = PyDict_GetItem(self->var_cbs, key);
 if (cb) {
  PyObject *pyval = marshal_value(type, val, val_len);
  PyObject *args = Py_BuildValue("(HsO)", surface_id, name, pyval);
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
  PyObject *args = Py_BuildValue("(HsO)", surface_id, name, pyval);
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

static void face_crashed_trampoline(facade_bind_t *b, void *ud) {
 FacadeBind *self = (FacadeBind *)ud;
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

static void disconnected_trampoline(facade_bind_t *b, void *ud) {
 FacadeBind *self = (FacadeBind *)ud;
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

static void ack_trampoline(facade_bind_t *b, int ok, const char *msg, void *ud) {
 FacadeBind *self = (FacadeBind *)ud;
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

static void state_trampoline(facade_bind_t *b, uint8_t cmd,
 const uint8_t *payload, uint16_t len, void *ud) {
 FacadeBind *self = (FacadeBind *)ud;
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

static void capture_trampoline(facade_bind_t *b, uint16_t surface_id,
 const uint8_t *png, uint32_t png_len, void *ud) {
 FacadeBind *self = (FacadeBind *)ud;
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

static void surface_closed_trampoline(facade_bind_t *b, uint16_t surface_id,
                                      uint8_t reason, uint32_t remaining,
                                      const char *text, void *ud) {
 FacadeBind *self = ud;
 PyGILState_STATE gstate = PyGILState_Ensure();
 if (self->surface_closed_cb) {
  PyObject *r = PyObject_CallFunction(self->surface_closed_cb, "HbIs",
                                      surface_id, reason, remaining,
                                      text ? text : "");
  if (r) Py_DECREF(r);
  else PyErr_Print();
 }
 PyGILState_Release(gstate);
}

static void surface_ready_trampoline(facade_bind_t *b, uint16_t surface_id,
                                     uint8_t reason, void *ud) {
 FacadeBind *self = ud;
 PyGILState_STATE gstate = PyGILState_Ensure();
 if (self->surface_ready_cb) {
  PyObject *r = PyObject_CallFunction(self->surface_ready_cb, "Hb",
                                      surface_id, reason);
  if (r) Py_DECREF(r);
  else PyErr_Print();
 }
 PyGILState_Release(gstate);
}

static int FacadeBind_init(FacadeBind *self, PyObject *args, PyObject *kwds) {
 const char *uri;
 static char *kwlist[] = {"uri", NULL};
 if (!PyArg_ParseTupleAndKeywords(args, kwds, "s", kwlist, &uri))
  return -1;
 self->bind = facade_bind_connect(uri);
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
 self->surface_closed_cb = NULL;
 self->surface_ready_cb = NULL;
 self->exc_type = NULL;
 self->exc_value = NULL;
 self->exc_tb = NULL;
 return 0;
}

static void FacadeBind_dealloc(FacadeBind *self) {
 if (self->bind) facade_bind_disconnect(self->bind);
 Py_XDECREF(self->signal_cbs);
 Py_XDECREF(self->var_cbs);
 Py_XDECREF(self->var_all_cb);
 Py_XDECREF(self->face_crashed_cb);
 Py_XDECREF(self->disconnected_cb);
 Py_XDECREF(self->ack_cb);
 Py_XDECREF(self->state_cb);
 Py_XDECREF(self->capture_cb);
 Py_XDECREF(self->surface_closed_cb);
 Py_XDECREF(self->surface_ready_cb);
 Py_XDECREF(self->exc_type);
 Py_XDECREF(self->exc_value);
 Py_XDECREF(self->exc_tb);
 Py_TYPE(self)->tp_free((PyObject *)self);
}

static PyObject *FacadeBind_hello(FacadeBind *self, PyObject *args, PyObject *kwds) {
 const char *app_name;
 int is_admin = 0;
 static char *kwlist[] = {"app_name", "is_admin", NULL};
 if (!PyArg_ParseTupleAndKeywords(args, kwds, "s|p", kwlist, &app_name, &is_admin))
  return NULL;
 int rc = facade_bind_hello(self->bind, app_name, is_admin);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "hello failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_register(FacadeBind *self, PyObject *args) {
 const char *bp;
 if (!PyArg_ParseTuple(args, "s", &bp))
  return NULL;
 int rc = facade_bind_register(self->bind, bp);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "register failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_on_signal(FacadeBind *self, PyObject *args) {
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
 int rc = facade_bind_on_signal(self->bind, name, signal_trampoline, self);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "on_signal failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_on_var(FacadeBind *self, PyObject *args) {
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
 int rc = facade_bind_on_var(self->bind, name, var_trampoline, self);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "on_var failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_on_var_all(FacadeBind *self, PyObject *args) {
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
 int rc = facade_bind_on_var_all(self->bind, var_trampoline, self);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "on_var_all failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_on_face_crashed(FacadeBind *self, PyObject *args) {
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
 int rc = facade_bind_on_face_crashed(self->bind, face_crashed_trampoline, self);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "on_face_crashed failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_on_disconnected(FacadeBind *self, PyObject *args) {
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
 int rc = facade_bind_on_disconnected(self->bind, disconnected_trampoline, self);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "on_disconnected failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_on_ack(FacadeBind *self, PyObject *args) {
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
 int rc = facade_bind_on_ack(self->bind, ack_trampoline, self);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "on_ack failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_on_state(FacadeBind *self, PyObject *args) {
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
 int rc = facade_bind_on_state(self->bind, state_trampoline, self);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "on_state failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_on_capture(FacadeBind *self, PyObject *args) {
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
 int rc = facade_bind_on_capture(self->bind, capture_trampoline, self);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "on_capture failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_on_surface_closed(FacadeBind *self, PyObject *args) {
 PyObject *callback;
 if (!PyArg_ParseTuple(args, "O", &callback))
  return NULL;
 if (!PyCallable_Check(callback)) {
  PyErr_SetString(PyExc_TypeError, "callback must be callable");
  return NULL;
 }
 Py_INCREF(callback);
 Py_XDECREF(self->surface_closed_cb);
 self->surface_closed_cb = callback;
 int rc = facade_bind_on_surface_closed(self->bind, surface_closed_trampoline, self);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "on_surface_closed failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_on_surface_ready(FacadeBind *self, PyObject *args) {
 PyObject *callback;
 if (!PyArg_ParseTuple(args, "O", &callback))
  return NULL;
 if (!PyCallable_Check(callback)) {
  PyErr_SetString(PyExc_TypeError, "callback must be callable");
  return NULL;
 }
 Py_INCREF(callback);
 Py_XDECREF(self->surface_ready_cb);
 self->surface_ready_cb = callback;
 int rc = facade_bind_on_surface_ready(self->bind, surface_ready_trampoline, self);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "on_surface_ready failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_reopen_surface(FacadeBind *self, PyObject *args) {
 uint16_t surface_id;
 const char *text = "";
 if (!PyArg_ParseTuple(args, "H|s", &surface_id, &text))
  return NULL;
 int rc = facade_bind_reopen_surface(self->bind, surface_id, text);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "reopen_surface failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_reload(FacadeBind *self, PyObject *args) {
 const char *bp = NULL;
 if (!PyArg_ParseTuple(args, "|s", &bp))
  return NULL;
 int rc = facade_bind_reload(self->bind, bp);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "reload failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_cmd_set_language(FacadeBind *self, PyObject *args) {
 const char *face = "";
 const char *lang = "";
 if (!PyArg_ParseTuple(args, "ss", &face, &lang))
  return NULL;
 int rc = facade_bind_cmd_set_language(self->bind, face, lang);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "cmd_set_language failed: %s",
               facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_cmd_import_i18n(FacadeBind *self, PyObject *args) {
 const char *identity = "";
 if (!PyArg_ParseTuple(args, "|s", &identity))
  return NULL;
 int rc = facade_bind_cmd_import_i18n(self->bind, identity);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "cmd_import_i18n failed: %s",
               facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_close_surface(FacadeBind *self, PyObject *args) {
 uint16_t surface_id;
 if (!PyArg_ParseTuple(args, "H", &surface_id))
  return NULL;
 int rc = facade_bind_close_surface(self->bind, surface_id);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "close_surface failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_quit(FacadeBind *self, PyObject *args) {
 (void)args;
 int rc = facade_bind_quit(self->bind);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "quit failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_capture_surface(FacadeBind *self, PyObject *args) {
 uint16_t surface_id;
 if (!PyArg_ParseTuple(args, "H", &surface_id))
  return NULL;
 int rc = facade_bind_capture_surface(self->bind, surface_id);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "capture_surface failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_send_signal_string(FacadeBind *self, PyObject *args) {
 const char *name, *val;
 if (!PyArg_ParseTuple(args, "sz", &name, &val))
  return NULL;
 uint16_t sid = facade_bind_surface_id(self->bind);
 int rc = facade_bind_send_signal_string_to(self->bind, sid, name, val);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "send_signal_string failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_send_signal_int(FacadeBind *self, PyObject *args) {
 const char *name;
 long val;
 if (!PyArg_ParseTuple(args, "sl", &name, &val))
  return NULL;
 int32_t v = (int32_t)val;
 uint16_t sid = facade_bind_surface_id(self->bind);
 int rc = facade_bind_send_signal_int_to(self->bind, sid, name, v);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "send_signal_int failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_send_signal_float(FacadeBind *self, PyObject *args) {
 const char *name;
 double val;
 if (!PyArg_ParseTuple(args, "sd", &name, &val))
  return NULL;
 uint16_t sid = facade_bind_surface_id(self->bind);
 int rc = facade_bind_send_signal_float_to(self->bind, sid, name, val);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "send_signal_float failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_send_signal_none(FacadeBind *self, PyObject *args) {
 const char *name;
 if (!PyArg_ParseTuple(args, "s", &name))
  return NULL;
 uint16_t sid = facade_bind_surface_id(self->bind);
 int rc = facade_bind_send_signal_none_to(self->bind, sid, name);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "send_signal_none failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_send_var_string(FacadeBind *self, PyObject *args) {
 const char *name, *val;
 if (!PyArg_ParseTuple(args, "sz", &name, &val))
  return NULL;
 uint16_t sid = facade_bind_surface_id(self->bind);
 int rc = facade_bind_send_var_string_to(self->bind, sid, name, val);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "send_var_string failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_send_var_int(FacadeBind *self, PyObject *args) {
 const char *name;
 long val;
 if (!PyArg_ParseTuple(args, "sl", &name, &val))
  return NULL;
 int32_t v = (int32_t)val;
 uint16_t sid = facade_bind_surface_id(self->bind);
 int rc = facade_bind_send_var_int_to(self->bind, sid, name, v);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "send_var_int failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_send_var_float(FacadeBind *self, PyObject *args) {
 const char *name;
 double val;
 if (!PyArg_ParseTuple(args, "sd", &name, &val))
  return NULL;
 uint16_t sid = facade_bind_surface_id(self->bind);
 int rc = facade_bind_send_var_float_to(self->bind, sid, name, val);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "send_var_float failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_send_var_bool(FacadeBind *self, PyObject *args) {
 const char *name;
 PyObject *val;
 if (!PyArg_ParseTuple(args, "sO", &name, &val))
  return NULL;
 int b = PyObject_IsTrue(val);
 uint16_t sid = facade_bind_surface_id(self->bind);
 int rc = facade_bind_send_var_bool_to(self->bind, sid, name, b);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "send_var_bool failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_send_shutdown(FacadeBind *self, PyObject *Py_UNUSED(ignored)) {
 int rc = facade_bind_send_shutdown(self->bind);
 if (rc != 0) {
  PyErr_Format(PyExc_RuntimeError, "send_shutdown failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_poll(FacadeBind *self, PyObject *args) {
 int timeout_ms = 16;
 if (!PyArg_ParseTuple(args, "|i", &timeout_ms))
  return NULL;
 int rc = facade_bind_poll(self->bind, timeout_ms);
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
  PyErr_Format(PyExc_RuntimeError, "poll failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 return PyLong_FromLong(rc);
}

static PyObject *FacadeBind_drain(FacadeBind *self, PyObject *Py_UNUSED(ignored)) {
 int rc = facade_bind_drain(self->bind);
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
  PyErr_Format(PyExc_RuntimeError, "drain failed: %s", facade_bind_error_string(rc));
  return NULL;
 }
 return PyLong_FromLong(rc);
}

static PyObject *FacadeBind_disconnect(FacadeBind *self, PyObject *Py_UNUSED(ignored)) {
 if (self->bind) {
  facade_bind_disconnect(self->bind);
  self->bind = NULL;
 }
 Py_RETURN_NONE;
}

static PyObject *FacadeBind_get_fd(FacadeBind *self, void *closure) {
 int fd = facade_bind_fd(self->bind);
 return PyLong_FromLong(fd);
}

static PyObject *FacadeBind_get_surface_id(FacadeBind *self, void *closure) {
 uint16_t sid = facade_bind_surface_id(self->bind);
 return PyLong_FromUnsignedLong(sid);
}

static PyMethodDef FacadeBind_methods[] = {
 {"hello", (PyCFunction)FacadeBind_hello, METH_VARARGS|METH_KEYWORDS, "Send HELLO to facaded"},
 {"register", (PyCFunction)FacadeBind_register, METH_VARARGS, "Register blueprint"},
 {"on_signal", (PyCFunction)FacadeBind_on_signal, METH_VARARGS, "Register signal callback"},
 {"on_var", (PyCFunction)FacadeBind_on_var, METH_VARARGS, "Register var callback"},
 {"on_var_all", (PyCFunction)FacadeBind_on_var_all, METH_VARARGS, "Register catch-all var callback"},
 {"on_face_crashed", (PyCFunction)FacadeBind_on_face_crashed, METH_VARARGS, "Register face crashed callback"},
 {"on_disconnected", (PyCFunction)FacadeBind_on_disconnected, METH_VARARGS, "Register disconnected callback"},
 {"on_ack", (PyCFunction)FacadeBind_on_ack, METH_VARARGS, "Register ack callback"},
 {"on_state", (PyCFunction)FacadeBind_on_state, METH_VARARGS, "Register state callback"},
 {"on_capture", (PyCFunction)FacadeBind_on_capture, METH_VARARGS, "Register capture callback"},
 {"on_surface_closed", (PyCFunction)FacadeBind_on_surface_closed, METH_VARARGS, "Register surface-closed callback (reason, remaining, text)"},
 {"on_surface_ready", (PyCFunction)FacadeBind_on_surface_ready, METH_VARARGS, "Register surface-ready callback (surface_id, reason)"},
 {"reopen_surface", (PyCFunction)FacadeBind_reopen_surface, METH_VARARGS, "Countermand close with Because text"},
 {"reload", (PyCFunction)FacadeBind_reload, METH_VARARGS, "Reload blueprint (admin)"},
 {"cmd_set_language", (PyCFunction)FacadeBind_cmd_set_language, METH_VARARGS, "CMD_SET_LANGUAGE (admin)"},
 {"cmd_import_i18n", (PyCFunction)FacadeBind_cmd_import_i18n, METH_VARARGS, "CMD_IMPORT_I18N (admin)"},
 {"close_surface", (PyCFunction)FacadeBind_close_surface, METH_VARARGS, "Close a surface"},
 {"quit", (PyCFunction)FacadeBind_quit, METH_NOARGS, "Send QUIT"},
 {"capture_surface", (PyCFunction)FacadeBind_capture_surface, METH_VARARGS, "Request surface capture"},
 {"send_signal_string", (PyCFunction)FacadeBind_send_signal_string, METH_VARARGS, "Send string signal"},
 {"send_signal_int", (PyCFunction)FacadeBind_send_signal_int, METH_VARARGS, "Send int signal"},
 {"send_signal_float", (PyCFunction)FacadeBind_send_signal_float, METH_VARARGS, "Send float signal"},
 {"send_signal_none", (PyCFunction)FacadeBind_send_signal_none, METH_VARARGS, "Send none signal"},
 {"send_var_string", (PyCFunction)FacadeBind_send_var_string, METH_VARARGS, "Send string var"},
 {"send_var_int", (PyCFunction)FacadeBind_send_var_int, METH_VARARGS, "Send int var"},
 {"send_var_float", (PyCFunction)FacadeBind_send_var_float, METH_VARARGS, "Send float var"},
 {"send_var_bool", (PyCFunction)FacadeBind_send_var_bool, METH_VARARGS, "Send bool var"},
 {"send_shutdown", (PyCFunction)FacadeBind_send_shutdown, METH_NOARGS, "Send shutdown"},
 {"poll", (PyCFunction)FacadeBind_poll, METH_VARARGS, "Poll for events (timeout_ms)"},
 {"drain", (PyCFunction)FacadeBind_drain, METH_NOARGS, "Drain all pending events"},
 {"disconnect", (PyCFunction)FacadeBind_disconnect, METH_NOARGS, "Disconnect"},
 {NULL}
};

static PyGetSetDef FacadeBind_getset[] = {
 {"fd", (getter)FacadeBind_get_fd, NULL, "File descriptor", NULL},
 {"surface_id", (getter)FacadeBind_get_surface_id, NULL, "Surface ID", NULL},
 {NULL}
};

static PyTypeObject FacadeBind_Type = {
 PyVarObject_HEAD_INIT(NULL, 0)
 .tp_name = "_facade_bind.Bind",
 .tp_basicsize = sizeof(FacadeBind),
 .tp_dealloc = (destructor)FacadeBind_dealloc,
 .tp_flags = Py_TPFLAGS_DEFAULT,
 .tp_doc = "Facade bind connection",
 .tp_methods = FacadeBind_methods,
 .tp_getset = FacadeBind_getset,
 .tp_init = (initproc)FacadeBind_init,
 .tp_new = PyType_GenericNew,
};

static PyMethodDef module_methods[] = {
 {NULL}
};

static struct PyModuleDef _facade_bind_module = {
 PyModuleDef_HEAD_INIT,
 "_facade_bind",
 "Python bindings for libfacade-bind",
 -1,
 module_methods,
 NULL, NULL, NULL, NULL
};

PyMODINIT_FUNC PyInit__facade_bind(void) {
 PyObject *m;
 if (PyType_Ready(&FacadeBind_Type) < 0)
  return NULL;
 m = PyModule_Create(&_facade_bind_module);
 if (!m)
  return NULL;
 Py_INCREF(&FacadeBind_Type);
 if (PyModule_AddObject(m, "Bind", (PyObject *)&FacadeBind_Type) < 0) {
  Py_DECREF(&FacadeBind_Type);
  Py_DECREF(m);
  return NULL;
 }
 return m;
}
