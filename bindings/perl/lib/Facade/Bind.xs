#include "EXTERN.h"
#include "perl.h"
#include "XSUB.h"

#include "bind.h"
#include "wire.h"

/* Global hash: pointer → callbacks SV */
static HV *cb_table = NULL;

typedef struct {
    SV *signal_cb;
    SV *var_cb;
    SV *var_all_cb;
    SV *face_crashed_cb;
    SV *disconnected_cb;
    SV *ack_cb;
    SV *state_cb;
    SV *surface_closed_cb;
    SV *surface_ready_cb;
} PerlCallbacks;

static PerlCallbacks *get_cb(facade_bind_t *b) {
    UV key = PTR2UV(b);
    SV **svp = hv_fetch(cb_table, (char *)&key, sizeof(key), 0);
    if (!svp) return NULL;
    return (PerlCallbacks *)SvPV_nolen(*svp);
}

/* --- Trampolines --- */

static void signal_trampoline(facade_bind_t *b, uint16_t surface_id,
                              const char *name, uint8_t type, const void *val,
                              uint16_t val_len, void *ud) {
    PerlCallbacks *cb = get_cb(b);
    if (!cb || !cb->signal_cb) return;
    dSP; ENTER; SAVETMPS;
    PUSHMARK(SP);
    XPUSHs(sv_2mortal(newSViv(surface_id)));
    XPUSHs(sv_2mortal(newSVpv(name, 0)));
    XPUSHs(sv_2mortal(newSViv(type)));
    if (val && val_len > 0)
        XPUSHs(sv_2mortal(newSVpvn((const char *)val, val_len)));
    else
        XPUSHs(&PL_sv_undef);
    PUTBACK;
    call_sv(cb->signal_cb, G_DISCARD);
    FREETMPS; LEAVE;
}

static void var_trampoline(facade_bind_t *b, uint16_t surface_id,
                           const char *name, uint8_t type, const void *val,
                           uint16_t val_len, void *ud) {
    PerlCallbacks *cb = get_cb(b);
    if (!cb) return;
    dSP; ENTER; SAVETMPS;
    PUSHMARK(SP);
    XPUSHs(sv_2mortal(newSViv(surface_id)));
    XPUSHs(sv_2mortal(newSVpv(name, 0)));
    XPUSHs(sv_2mortal(newSViv(type)));
    if (val && val_len > 0)
        XPUSHs(sv_2mortal(newSVpvn((const char *)val, val_len)));
    else
        XPUSHs(&PL_sv_undef);
    PUTBACK;
    if (cb->var_cb) call_sv(cb->var_cb, G_DISCARD);
    if (cb->var_all_cb) call_sv(cb->var_all_cb, G_DISCARD);
    FREETMPS; LEAVE;
}

static void face_crashed_trampoline(facade_bind_t *b, void *ud) {
    PerlCallbacks *cb = get_cb(b);
    if (!cb || !cb->face_crashed_cb) return;
    dSP; ENTER; SAVETMPS;
    PUSHMARK(SP); PUTBACK;
    call_sv(cb->face_crashed_cb, G_DISCARD);
    FREETMPS; LEAVE;
}

static void disconnected_trampoline(facade_bind_t *b, void *ud) {
    PerlCallbacks *cb = get_cb(b);
    if (!cb || !cb->disconnected_cb) return;
    dSP; ENTER; SAVETMPS;
    PUSHMARK(SP); PUTBACK;
    call_sv(cb->disconnected_cb, G_DISCARD);
    FREETMPS; LEAVE;
}

static void ack_trampoline(facade_bind_t *b, int ok,
                           const char *msg, void *ud) {
    PerlCallbacks *cb = get_cb(b);
    if (!cb || !cb->ack_cb) return;
    dSP; ENTER; SAVETMPS;
    PUSHMARK(SP);
    XPUSHs(sv_2mortal(newSViv(ok)));
    XPUSHs(sv_2mortal(newSVpv(msg, 0)));
    PUTBACK;
    call_sv(cb->ack_cb, G_DISCARD);
    FREETMPS; LEAVE;
}

static void state_trampoline(facade_bind_t *b, uint8_t msg_type,
                             const uint8_t *payload, uint16_t len, void *ud) {
    PerlCallbacks *cb = get_cb(b);
    if (!cb || !cb->state_cb) return;
    dSP; ENTER; SAVETMPS;
    PUSHMARK(SP);
    XPUSHs(sv_2mortal(newSViv(msg_type)));
    if (payload && len > 0)
        XPUSHs(sv_2mortal(newSVpvn((const char *)payload, len)));
    else
        XPUSHs(&PL_sv_undef);
    PUTBACK;
    call_sv(cb->state_cb, G_DISCARD);
    FREETMPS; LEAVE;
}

static void surface_closed_trampoline(facade_bind_t *b, uint16_t surface_id,
                                      uint8_t reason, uint32_t remaining,
                                      const char *text, void *ud) {
    PerlCallbacks *cb = get_cb(b);
    if (!cb || !cb->surface_closed_cb) return;
    dSP; ENTER; SAVETMPS;
    PUSHMARK(SP);
    XPUSHs(sv_2mortal(newSViv(surface_id)));
    XPUSHs(sv_2mortal(newSViv(reason)));
    XPUSHs(sv_2mortal(newSViv(remaining)));
    XPUSHs(sv_2mortal(newSVpv(text ? text : "", 0)));
    PUTBACK;
    call_sv(cb->surface_closed_cb, G_DISCARD);
    FREETMPS; LEAVE;
}

static void surface_ready_trampoline(facade_bind_t *b, uint16_t surface_id,
                                     uint8_t reason, void *ud) {
    PerlCallbacks *cb = get_cb(b);
    if (!cb || !cb->surface_ready_cb) return;
    dSP; ENTER; SAVETMPS;
    PUSHMARK(SP);
    XPUSHs(sv_2mortal(newSViv(surface_id)));
    XPUSHs(sv_2mortal(newSViv(reason)));
    PUTBACK;
    call_sv(cb->surface_ready_cb, G_DISCARD);
    FREETMPS; LEAVE;
}

#define BIND_PTR(sv) ((facade_bind_t *)SvUV(SvRV(sv)))

MODULE = Facade::Bind    PACKAGE = Facade::Bind

SV *
new(class, uri)
    const char *class
    const char *uri
    CODE:
    {
        if (!cb_table) cb_table = newHV();
        facade_bind_t *b = facade_bind_connect(uri);
        if (!b) XSRETURN_UNDEF;

        PerlCallbacks *cb = calloc(1, sizeof(PerlCallbacks));
        UV key = PTR2UV(b);
        SV *cb_sv = newSVuv(PTR2UV(cb));
        hv_store(cb_table, (char *)&key, sizeof(key), cb_sv, 0);

        RETVAL = sv_setref_uv(newSV(0), class, key);
    }
    OUTPUT:
        RETVAL

void
DESTROY(self)
    SV *self
    CODE:
    {
        if (!SvOK(self) || !SvRV(self)) return;
        facade_bind_t *b = BIND_PTR(self);
        UV key = PTR2UV(b);
        SV **svp = hv_fetch(cb_table, (char *)&key, sizeof(key), 0);
        if (svp) {
            PerlCallbacks *cb = (PerlCallbacks *)SvUV(*svp);
            if (cb) {
                SvREFCNT_dec(cb->signal_cb);
                SvREFCNT_dec(cb->var_cb);
                SvREFCNT_dec(cb->var_all_cb);
                SvREFCNT_dec(cb->face_crashed_cb);
                SvREFCNT_dec(cb->disconnected_cb);
                SvREFCNT_dec(cb->ack_cb);
                SvREFCNT_dec(cb->state_cb);
                SvREFCNT_dec(cb->surface_closed_cb);
                SvREFCNT_dec(cb->surface_ready_cb);
                free(cb);
            }
            hv_delete(cb_table, (char *)&key, sizeof(key), G_DISCARD);
        }
        facade_bind_disconnect(b);
    }

int
hello(self, app_name, is_admin=0)
    SV *self
    const char *app_name
    int is_admin
    CODE:
        RETVAL = facade_bind_hello(BIND_PTR(self), app_name, is_admin);
    OUTPUT:
        RETVAL

int
register(self, bp)
    SV *self
    const char *bp
    CODE:
        RETVAL = facade_bind_register(BIND_PTR(self), bp);
    OUTPUT:
        RETVAL

int
poll(self, timeout_ms=100)
    SV *self
    int timeout_ms
    CODE:
        RETVAL = facade_bind_poll(BIND_PTR(self), timeout_ms);
    OUTPUT:
        RETVAL

int
drain(self)
    SV *self
    CODE:
        RETVAL = facade_bind_drain(BIND_PTR(self));
    OUTPUT:
        RETVAL

void
disconnect(self)
    SV *self
    CODE:
        facade_bind_disconnect(BIND_PTR(self));

int
fd(self)
    SV *self
    CODE:
        RETVAL = facade_bind_fd(BIND_PTR(self));
    OUTPUT:
        RETVAL

unsigned short
surface_id(self)
    SV *self
    CODE:
        RETVAL = facade_bind_surface_id(BIND_PTR(self));
    OUTPUT:
        RETVAL

int
send_signal_string(self, name, val)
    SV *self
    const char *name
    const char *val
    CODE:
        RETVAL = facade_bind_send_signal_string_to(BIND_PTR(self),
            facade_bind_surface_id(BIND_PTR(self)), name, val);
    OUTPUT:
        RETVAL

int
send_var_string(self, name, val)
    SV *self
    const char *name
    const char *val
    CODE:
        RETVAL = facade_bind_send_var_string_to(BIND_PTR(self),
            facade_bind_surface_id(BIND_PTR(self)), name, val);
    OUTPUT:
        RETVAL

int
send_shutdown(self)
    SV *self
    CODE:
        RETVAL = facade_bind_send_shutdown(BIND_PTR(self));
    OUTPUT:
        RETVAL

void
on_signal(self, name, cb)
    SV *self
    const char *name
    SV *cb
    CODE:
    {
        facade_bind_t *b = BIND_PTR(self);
        PerlCallbacks *cbs = get_cb(b);
        if (!cbs) XSRETURN_UNDEF;
        SvREFCNT_dec(cbs->signal_cb);
        cbs->signal_cb = newSVsv(cb);
        facade_bind_on_signal(b, name, signal_trampoline, NULL);
    }

void
on_var(self, name, cb)
    SV *self
    const char *name
    SV *cb
    CODE:
    {
        facade_bind_t *b = BIND_PTR(self);
        PerlCallbacks *cbs = get_cb(b);
        if (!cbs) XSRETURN_UNDEF;
        SvREFCNT_dec(cbs->var_cb);
        cbs->var_cb = newSVsv(cb);
        facade_bind_on_var(b, name, var_trampoline, NULL);
    }

void
on_var_all(self, cb)
    SV *self
    SV *cb
    CODE:
    {
        facade_bind_t *b = BIND_PTR(self);
        PerlCallbacks *cbs = get_cb(b);
        if (!cbs) XSRETURN_UNDEF;
        SvREFCNT_dec(cbs->var_all_cb);
        cbs->var_all_cb = newSVsv(cb);
        facade_bind_on_var_all(b, var_trampoline, NULL);
    }

void
on_face_crashed(self, cb)
    SV *self
    SV *cb
    CODE:
    {
        facade_bind_t *b = BIND_PTR(self);
        PerlCallbacks *cbs = get_cb(b);
        if (!cbs) XSRETURN_UNDEF;
        SvREFCNT_dec(cbs->face_crashed_cb);
        cbs->face_crashed_cb = newSVsv(cb);
        facade_bind_on_face_crashed(b, face_crashed_trampoline, NULL);
    }

void
on_surface_closed(self, cb)
    SV *self
    SV *cb
  CODE:
    {
        facade_bind_t *b = BIND_PTR(self);
        PerlCallbacks *c = get_cb(b);
        if (c) {
            if (c->surface_closed_cb) SvREFCNT_dec(c->surface_closed_cb);
            c->surface_closed_cb = SvREFCNT_inc(cb);
        }
        facade_bind_on_surface_closed(b, surface_closed_trampoline, NULL);
    }

void
on_surface_ready(self, cb)
    SV *self
    SV *cb
  CODE:
    {
        facade_bind_t *b = BIND_PTR(self);
        PerlCallbacks *c = get_cb(b);
        if (c) {
            if (c->surface_ready_cb) SvREFCNT_dec(c->surface_ready_cb);
            c->surface_ready_cb = SvREFCNT_inc(cb);
        }
        facade_bind_on_surface_ready(b, surface_ready_trampoline, NULL);
    }

void
reopen_surface(self, surface_id, text = "")
    SV *self
    unsigned short surface_id
    const char *text
  CODE:
    if (facade_bind_reopen_surface(BIND_PTR(self), (uint16_t)surface_id, text) != 0)
        croak("reopen_surface failed");

void
close_surface(self, surface_id)
    SV *self
    unsigned short surface_id
  CODE:
    if (facade_bind_close_surface(BIND_PTR(self), (uint16_t)surface_id) != 0)
        croak("close_surface failed");

void
quit(self)
    SV *self
  CODE:
    facade_bind_quit(BIND_PTR(self));

void
on_disconnected(self, cb)
    SV *self
    SV *cb
    CODE:
    {
        facade_bind_t *b = BIND_PTR(self);
        PerlCallbacks *cbs = get_cb(b);
        if (!cbs) XSRETURN_UNDEF;
        SvREFCNT_dec(cbs->disconnected_cb);
        cbs->disconnected_cb = newSVsv(cb);
        facade_bind_on_disconnected(b, disconnected_trampoline, NULL);
    }

void
on_ack(self, cb)
    SV *self
    SV *cb
    CODE:
    {
        facade_bind_t *b = BIND_PTR(self);
        PerlCallbacks *cbs = get_cb(b);
        if (!cbs) XSRETURN_UNDEF;
        SvREFCNT_dec(cbs->ack_cb);
        cbs->ack_cb = newSVsv(cb);
        facade_bind_on_ack(b, ack_trampoline, NULL);
    }

void
on_state(self, cb)
    SV *self
    SV *cb
    CODE:
    {
        facade_bind_t *b = BIND_PTR(self);
        PerlCallbacks *cbs = get_cb(b);
        if (!cbs) XSRETURN_UNDEF;
        SvREFCNT_dec(cbs->state_cb);
        cbs->state_cb = newSVsv(cb);
        facade_bind_on_state(b, state_trampoline, NULL);
    }

SV *
error_string(err)
    int err
    CODE:
        RETVAL = newSVpv(facade_bind_error_string(err), 0);
    OUTPUT:
        RETVAL
