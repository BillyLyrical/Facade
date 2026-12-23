package facade

/*
#cgo CFLAGS: -I../../facade/sdk/2025/include -I../../facade/src/bind -I../../facade/src/com
#cgo LDFLAGS: -L../../facade/lib -lfacade-bind -lnng
#include "bind.h"
#include <facade/wire.h>
#include <stdlib.h>

extern void c_signal_trampoline(facade_bind_t *b, uint16_t surface_id,
                                 const char *name, uint8_t type,
                                 const void *val, uint16_t val_len, void *ud);
extern void c_var_trampoline(facade_bind_t *b, uint16_t surface_id,
                              const char *name, uint8_t type,
                              const void *val, uint16_t val_len, void *ud);
extern void c_face_crashed_trampoline(facade_bind_t *b, void *ud);
extern void c_disconnected_trampoline(facade_bind_t *b, void *ud);
extern void c_ack_trampoline(facade_bind_t *b, int ok, const char *msg, void *ud);
extern void c_state_trampoline(facade_bind_t *b, uint8_t msg_type,
                                const uint8_t *payload, uint16_t len, void *ud);
extern void c_capture_trampoline(facade_bind_t *b, uint16_t surface_id,
                                 const uint8_t *png, uint32_t png_len, void *ud);
extern void c_surface_closed_trampoline(facade_bind_t *b, uint16_t surface_id,
                                        uint8_t reason, uint32_t remaining,
                                        const char *text, void *ud);
extern void c_surface_ready_trampoline(facade_bind_t *b, uint16_t surface_id,
                                       uint8_t reason, void *ud);
*/
import "C"

import (
	"errors"
	"sync"
	"unsafe"
)

var (
	mu       sync.Mutex
	handlers = make(map[uintptr]*handlerSet)
	nextID   uintptr = 1
)

type handlerSet struct {
	// signals is per-name; OnSignal used to overwrite one slot so a second
	// handler (e.g. FilePicker + ComboBox) silently stole the first. C side
	// already stores one entry per name — match that here.
	signals      map[string]func(surfaceID uint16, name string, val any)
	signal       func(surfaceID uint16, name string, val any) // catch-all fallback
	varCb        func(surfaceID uint16, name string, val any)
	varAll       func(surfaceID uint16, name string, val any)
	faceCrashed  func()
	disconnected func()
	ack          func(ok bool, msg string)
	state        func(msgType uint8, payload []byte)
	capture      func(png []byte)
	surfaceClosed func(surfaceID uint16, reason uint8, remaining uint32, text string)
	surfaceReady  func(surfaceID uint16, reason uint8)
}

//export goSignalCB
func goSignalCB(ud unsafe.Pointer, surfaceID C.uint16_t, name *C.char, cType C.uint8_t,
	val unsafe.Pointer, valLen C.uint16_t) {
	id := uintptr(ud)
	mu.Lock()
	h, ok := handlers[id]
	mu.Unlock()
	if !ok {
		return
	}
	n := C.GoString(name)
	v := unmarshalValue(uint8(cType), val, uint16(valLen))
	sid := uint16(surfaceID)
	if h.signals != nil {
		if fn, found := h.signals[n]; found && fn != nil {
			fn(sid, n, v)
			return
		}
	}
	if h.signal != nil {
		h.signal(sid, n, v)
	}
}

//export goVarCB
func goVarCB(ud unsafe.Pointer, surfaceID C.uint16_t, name *C.char, cType C.uint8_t,
	val unsafe.Pointer, valLen C.uint16_t) {
	id := uintptr(ud)
	mu.Lock()
	h, ok := handlers[id]
	mu.Unlock()
	if !ok {
		return
	}
	v := unmarshalValue(uint8(cType), val, uint16(valLen))
	n := C.GoString(name)
	sid := uint16(surfaceID)
	if h.varCb != nil {
		h.varCb(sid, n, v)
	}
	if h.varAll != nil {
		h.varAll(sid, n, v)
	}
}

//export goFaceCrashedCB
func goFaceCrashedCB(ud unsafe.Pointer) {
	id := uintptr(ud)
	mu.Lock()
	h, ok := handlers[id]
	mu.Unlock()
	if ok && h.faceCrashed != nil {
		h.faceCrashed()
	}
}

//export goDisconnectedCB
func goDisconnectedCB(ud unsafe.Pointer) {
	id := uintptr(ud)
	mu.Lock()
	h, ok := handlers[id]
	mu.Unlock()
	if ok && h.disconnected != nil {
		h.disconnected()
	}
}

//export goAckCB
func goAckCB(ud unsafe.Pointer, ok C.int, msg *C.char) {
	id := uintptr(ud)
	mu.Lock()
	h, found := handlers[id]
	mu.Unlock()
	if found && h.ack != nil {
		h.ack(ok != 0, C.GoString(msg))
	}
}

//export goStateCB
func goStateCB(ud unsafe.Pointer, msgType C.uint8_t, payload *C.uint8_t, len C.uint16_t) {
	id := uintptr(ud)
	mu.Lock()
	h, ok := handlers[id]
	mu.Unlock()
	if ok && h.state != nil {
		var data []byte
		if payload != nil && len > 0 {
			data = C.GoBytes(unsafe.Pointer(payload), C.int(len))
		}
		h.state(uint8(msgType), data)
	}
}

//export goCaptureCB
func goCaptureCB(ud unsafe.Pointer, surfaceID C.uint16_t, png *C.uint8_t, pngLen C.uint32_t) {
	id := uintptr(ud)
	mu.Lock()
	h, ok := handlers[id]
	mu.Unlock()
	if ok && h.capture != nil {
		var data []byte
		if png != nil && pngLen > 0 {
			data = C.GoBytes(unsafe.Pointer(png), C.int(pngLen))
		}
		h.capture(data)
	}
}

//export goSurfaceClosedCB
func goSurfaceClosedCB(ud unsafe.Pointer, surfaceID C.uint16_t, reason C.uint8_t,
	remaining C.uint32_t, text *C.char) {
	id := uintptr(ud)
	mu.Lock()
	h, ok := handlers[id]
	mu.Unlock()
	if ok && h.surfaceClosed != nil {
		h.surfaceClosed(uint16(surfaceID), uint8(reason), uint32(remaining),
			C.GoString(text))
	}
}

//export goSurfaceReadyCB
func goSurfaceReadyCB(ud unsafe.Pointer, surfaceID C.uint16_t, reason C.uint8_t) {
	id := uintptr(ud)
	mu.Lock()
	h, ok := handlers[id]
	mu.Unlock()
	if ok && h.surfaceReady != nil {
		h.surfaceReady(uint16(surfaceID), uint8(reason))
	}
}

const (
	TagString = 1
	TagInt    = 2
	TagFloat  = 3
	TagBool   = 4
)

func unmarshalValue(cType uint8, val unsafe.Pointer, valLen uint16) any {
	switch cType {
	case TagString:
		if val == nil || valLen == 0 {
			return ""
		}
		// Wire TAG_STRING is NUL-terminated (val_len = strlen+1).
		// GoStringN would embed that NUL and break os.ReadFile paths.
		return C.GoString((*C.char)(val))
	case TagInt:
		if val == nil || valLen < 4 {
			return int32(0)
		}
		return *(*int32)(val)
	case TagFloat:
		if val == nil || valLen < 8 {
			return float64(0)
		}
		return *(*float64)(val)
	case TagBool:
		if val == nil || valLen < 1 {
			return false
		}
		return *(*uint8)(val) != 0
	default:
		return nil
	}
}

type Bind struct {
	ptr  *C.facade_bind_t
	id   uintptr
	hset *handlerSet
}

func Connect(uri string) (*Bind, error) {
	cUri := C.CString(uri)
	defer C.free(unsafe.Pointer(cUri))

	p := C.facade_bind_connect(cUri)
	if p == nil {
		return nil, errors.New("connect failed")
	}

	mu.Lock()
	id := nextID
	nextID++
	hs := &handlerSet{}
	handlers[id] = hs
	mu.Unlock()

	return &Bind{ptr: p, id: id, hset: hs}, nil
}

func (b *Bind) Close() {
	if b.ptr != nil {
		C.facade_bind_disconnect(b.ptr)
		b.ptr = nil
		mu.Lock()
		delete(handlers, b.id)
		mu.Unlock()
	}
}

func (b *Bind) Hello(appName string, isAdmin bool) error {
	cName := C.CString(appName)
	defer C.free(unsafe.Pointer(cName))
	admin := 0
	if isAdmin {
		admin = 1
	}
	rc := C.facade_bind_hello(b.ptr, cName, C.int(admin))
	if rc != 0 {
		return errors.New(C.GoString(C.facade_bind_error_string(rc)))
	}
	return nil
}

func (b *Bind) Register(blueprint string) error {
	cBp := C.CString(blueprint)
	defer C.free(unsafe.Pointer(cBp))
	rc := C.facade_bind_register(b.ptr, cBp)
	if rc != 0 {
		return errors.New(C.GoString(C.facade_bind_error_string(rc)))
	}
	return nil
}

func (b *Bind) OnSignal(name string, fn func(surfaceID uint16, name string, val any)) {
	cName := C.CString(name)
	defer C.free(unsafe.Pointer(cName))
	if b.hset.signals == nil {
		b.hset.signals = make(map[string]func(surfaceID uint16, name string, val any))
	}
	b.hset.signals[name] = fn
	C.facade_bind_on_signal(b.ptr, cName,
		(C.facade_signal_fn)(unsafe.Pointer(C.c_signal_trampoline)), unsafe.Pointer(b.id))
}

func (b *Bind) OnVar(name string, fn func(surfaceID uint16, name string, val any)) {
	cName := C.CString(name)
	defer C.free(unsafe.Pointer(cName))
	b.hset.varCb = fn
	C.facade_bind_on_var(b.ptr, cName,
		(C.facade_var_fn)(unsafe.Pointer(C.c_var_trampoline)), unsafe.Pointer(b.id))
}

func (b *Bind) OnVarAll(fn func(surfaceID uint16, name string, val any)) {
	b.hset.varAll = fn
	C.facade_bind_on_var_all(b.ptr,
		(C.facade_var_fn)(unsafe.Pointer(C.c_var_trampoline)), unsafe.Pointer(b.id))
}

func (b *Bind) OnFaceCrashed(fn func()) {
	b.hset.faceCrashed = fn
	C.facade_bind_on_face_crashed(b.ptr,
		(C.facade_face_crashed_fn)(unsafe.Pointer(C.c_face_crashed_trampoline)), unsafe.Pointer(b.id))
}

func (b *Bind) OnDisconnected(fn func()) {
	b.hset.disconnected = fn
	C.facade_bind_on_disconnected(b.ptr,
		(C.facade_disconnected_fn)(unsafe.Pointer(C.c_disconnected_trampoline)), unsafe.Pointer(b.id))
}

func (b *Bind) OnAck(fn func(bool, string)) {
	b.hset.ack = fn
	C.facade_bind_on_ack(b.ptr,
		(C.facade_ack_fn)(unsafe.Pointer(C.c_ack_trampoline)), unsafe.Pointer(b.id))
}

func (b *Bind) OnState(fn func(uint8, []byte)) {
	b.hset.state = fn
	C.facade_bind_on_state(b.ptr,
		(C.facade_state_fn)(unsafe.Pointer(C.c_state_trampoline)), unsafe.Pointer(b.id))
}

func (b *Bind) OnCapture(fn func([]byte)) {
	b.hset.capture = fn
	C.facade_bind_on_capture(b.ptr,
		(C.facade_capture_fn)(unsafe.Pointer(C.c_capture_trampoline)), unsafe.Pointer(b.id))
}

func (b *Bind) OnSurfaceClosed(fn func(surfaceID uint16, reason uint8, remaining uint32, text string)) {
	b.hset.surfaceClosed = fn
	C.facade_bind_on_surface_closed(b.ptr,
		(C.facade_surface_closed_fn)(unsafe.Pointer(C.c_surface_closed_trampoline)),
		unsafe.Pointer(b.id))
}

func (b *Bind) OnSurfaceReady(fn func(surfaceID uint16, reason uint8)) {
	b.hset.surfaceReady = fn
	C.facade_bind_on_surface_ready(b.ptr,
		(C.facade_surface_ready_fn)(unsafe.Pointer(C.c_surface_ready_trampoline)),
		unsafe.Pointer(b.id))
}

func (b *Bind) ReopenSurface(surfaceID uint16, because string) error {
	cText := C.CString(because)
	defer C.free(unsafe.Pointer(cText))
	rc := C.facade_bind_reopen_surface(b.ptr, C.uint16_t(surfaceID), cText)
	if rc != 0 {
		return errors.New(C.GoString(C.facade_bind_error_string(rc)))
	}
	return nil
}

func (b *Bind) CaptureSurface(surfaceID uint16) error {
	rc := C.facade_bind_capture_surface(b.ptr, C.uint16_t(surfaceID))
	if rc != 0 {
		return errors.New(C.GoString(C.facade_bind_error_string(rc)))
	}
	return nil
}

func (b *Bind) SendSignalString(name, val string) error {
	cName := C.CString(name)
	defer C.free(unsafe.Pointer(cName))
	cVal := C.CString(val)
	defer C.free(unsafe.Pointer(cVal))
	rc := C.facade_bind_send_signal_string_to(b.ptr, C.uint16_t(b.SurfaceID()), cName, cVal)
	if rc != 0 {
		return errors.New(C.GoString(C.facade_bind_error_string(rc)))
	}
	return nil
}

func (b *Bind) SendSignalInt(name string, val int32) error {
	cName := C.CString(name)
	defer C.free(unsafe.Pointer(cName))
	v := C.int32_t(val)
	rc := C.facade_bind_send_signal_int_to(b.ptr, C.uint16_t(b.SurfaceID()), cName, v)
	if rc != 0 {
		return errors.New(C.GoString(C.facade_bind_error_string(rc)))
	}
	return nil
}

func (b *Bind) SendSignalFloat(name string, val float64) error {
	cName := C.CString(name)
	defer C.free(unsafe.Pointer(cName))
	v := C.double(val)
	rc := C.facade_bind_send_signal_float_to(b.ptr, C.uint16_t(b.SurfaceID()), cName, v)
	if rc != 0 {
		return errors.New(C.GoString(C.facade_bind_error_string(rc)))
	}
	return nil
}

func (b *Bind) SendSignalNone(name string) error {
	cName := C.CString(name)
	defer C.free(unsafe.Pointer(cName))
	rc := C.facade_bind_send_signal_none_to(b.ptr, C.uint16_t(b.SurfaceID()), cName)
	if rc != 0 {
		return errors.New(C.GoString(C.facade_bind_error_string(rc)))
	}
	return nil
}

func (b *Bind) SendVarString(name, val string) error {
	cName := C.CString(name)
	defer C.free(unsafe.Pointer(cName))
	cVal := C.CString(val)
	defer C.free(unsafe.Pointer(cVal))
	rc := C.facade_bind_send_var_string_to(b.ptr, C.uint16_t(b.SurfaceID()), cName, cVal)
	if rc != 0 {
		return errors.New(C.GoString(C.facade_bind_error_string(rc)))
	}
	return nil
}

func (b *Bind) SendVarInt(name string, val int32) error {
	cName := C.CString(name)
	defer C.free(unsafe.Pointer(cName))
	v := C.int32_t(val)
	rc := C.facade_bind_send_var_int_to(b.ptr, C.uint16_t(b.SurfaceID()), cName, v)
	if rc != 0 {
		return errors.New(C.GoString(C.facade_bind_error_string(rc)))
	}
	return nil
}

func (b *Bind) SendVarFloat(name string, val float64) error {
	cName := C.CString(name)
	defer C.free(unsafe.Pointer(cName))
	v := C.double(val)
	rc := C.facade_bind_send_var_float_to(b.ptr, C.uint16_t(b.SurfaceID()), cName, v)
	if rc != 0 {
		return errors.New(C.GoString(C.facade_bind_error_string(rc)))
	}
	return nil
}

func (b *Bind) SendVarBool(name string, val bool) error {
	cName := C.CString(name)
	defer C.free(unsafe.Pointer(cName))
	v := C.int(0)
	if val {
		v = 1
	}
	rc := C.facade_bind_send_var_bool_to(b.ptr, C.uint16_t(b.SurfaceID()), cName, v)
	if rc != 0 {
		return errors.New(C.GoString(C.facade_bind_error_string(rc)))
	}
	return nil
}

func (b *Bind) SendShutdown() error {
	rc := C.facade_bind_send_shutdown(b.ptr)
	if rc != 0 {
		return errors.New(C.GoString(C.facade_bind_error_string(rc)))
	}
	return nil
}

func (b *Bind) Poll(timeoutMs int) (int, error) {
	rc := C.facade_bind_poll(b.ptr, C.int(timeoutMs))
	if rc < 0 {
		return 0, errors.New(C.GoString(C.facade_bind_error_string(rc)))
	}
	return int(rc), nil
}

func (b *Bind) Drain() (int, error) {
	rc := C.facade_bind_drain(b.ptr)
	if rc < 0 {
		return 0, errors.New(C.GoString(C.facade_bind_error_string(rc)))
	}
	return int(rc), nil
}

func (b *Bind) FD() int {
	return int(C.facade_bind_fd(b.ptr))
}

func (b *Bind) SurfaceID() uint16 {
	return uint16(C.facade_bind_surface_id(b.ptr))
}
