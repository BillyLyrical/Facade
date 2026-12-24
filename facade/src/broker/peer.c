/* peer.c — N2 broker↔broker peer link (see facade/doc/network.md).
 *
 * Outbound: dial [peers] peer=quic://…, HELLO+PSK on CONNECT.
 * Inbound:  quic_listen accepts; first frame CMD_HELLO name="peer"+PSK.
 * Share:    NEW_SURFACE → local face on far side; FACE_READY reverse;
 *           FACE_VAR/FACE_SIGNAL both ways (broker-mediated).
 *
 * Tricky: libipc client ops live in the exe (HAVE_QUIC); this file is in
 * the .so and reaches them via transport_client_ops registered at startup.
 * Tricky: session_find requires app_handle!=0 — peer_role=2 sessions use
 * the quic handle and peer_role so FACE_HELLO still finds them. */

#define _POSIX_C_SOURCE 200809L
#include "peer.h"
#include "session/session.h"
#include "spawn.h"
#include "lifecycle/teardown.h"
#include "internal.h"
#include "../log.h"
#include "../com/transport.h"
#include "../com/message.h"
#include "../com/wire.h"
#include "../com/ipc_client.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>

/* Redial cadence for outbound peers (seconds). A may start long before B. */
#define PEER_REDIAL_S 2

/* Proxy app-channel clients (face ↔ peer) — slots align with peer_proxy_fds. */
ipc_client_t *facade_peer_proxy_cli[8];

#ifndef HAVE_QUIC
/* Stubs when picoquic not linked — config peers are ignored. */
int  peer_connect_all(facaded_t *m) { (void)m; return 0; }
void peer_shutdown(facaded_t *m) { (void)m; }
int  peer_share_allowed(facaded_t *m, const char *app_name) {
	(void)m; (void)app_name; return 0;
}
int  peer_any_outbound(facaded_t *m) { (void)m; return -1; }
int  peer_send_out(facaded_t *m, int idx, const void *data, size_t len) {
	(void)m; (void)idx; (void)data; (void)len; return -1;
}
int  peer_send_in(facaded_t *m, int handle, const void *data, size_t len) {
	(void)m; (void)handle; (void)data; (void)len; return -1;
}
int  peer_is_inbound(facaded_t *m, int handle) { (void)m; (void)handle; return 0; }
void peer_poll_out(facaded_t *m) { (void)m; }
void peer_handle_frame(facaded_t *m, int h, const uint8_t *d, uint16_t l) {
	(void)m; (void)h; (void)d; (void)l;
}
int  peer_handle_hello(facaded_t *m, int h, const uint8_t *p, uint16_t l) {
	(void)m; (void)h; (void)p; (void)l; return 0;
}
void peer_on_out_connected(facaded_t *m, int idx) { (void)m; (void)idx; }
int  peer_proxy_connect(facaded_t *m, facade_session_t *s, const char *u) {
	(void)m; (void)s; (void)u; return -1;
}
void peer_proxy_poll(facaded_t *m) { (void)m; }
void peer_notify_face_ready(facaded_t *m, facade_session_t *s, uint8_t id) {
	(void)m; (void)s; (void)id;
}
int  peer_forward_app_data(facaded_t *m, facade_session_t *s, uint8_t c,
    uint8_t id, const uint8_t *p, uint16_t l) {
	(void)m; (void)s; (void)c; (void)id; (void)p; (void)l; return -1;
}
int  peer_send_tree(facaded_t *m, facade_session_t *s, const void *d, size_t n) {
	(void)m; (void)s; (void)d; (void)n; return -1;
}
void peer_notify_close(facaded_t *m, facade_session_t *s, uint8_t surfid,
                       uint8_t reason) {
	(void)m; (void)s; (void)surfid; (void)reason;
}
#else /* HAVE_QUIC */

#include <stdio.h>
#include <poll.h>

static facade_peer_t *peers(facaded_t *m) {
	return (facade_peer_t *)m->peers;
}

/* --- share list --- */

int peer_share_allowed(facaded_t *m, const char *app_name) {
	if (!m || !m->config || !m->config->share || !m->config->share[0])
		return 0;
	if (!app_name || !app_name[0])
		return 0;
	const char *list = m->config->share;
	if (strcmp(list, "*") == 0)
		return 1;
	/* comma-separated names */
	const char *p = list;
	while (*p) {
		while (*p == ',' || isspace((unsigned char)*p)) p++;
		const char *start = p;
		while (*p && *p != ',') p++;
		size_t n = (size_t)(p - start);
		while (n > 0 && isspace((unsigned char)start[n - 1])) n--;
		if (n == strlen(app_name) && strncmp(start, app_name, n) == 0)
			return 1;
	}
	return 0;
}

int peer_any_outbound(facaded_t *m) {
	if (!m || !m->peers) return -1;
	facade_peer_t *ps = peers(m);
	/* N3: share bridge requires PSK-authed peer (OK_HELLO), not mere QUIC connect. */
	for (int i = 0; i < m->peer_count; i++)
		if (ps[i].is_outbound && ps[i].connected && ps[i].authed && ps[i].t)
			return i;
	return -1;
}

int peer_is_inbound(facaded_t *m, int handle) {
	if (!m) return 0;
	for (int i = 0; i < 8; i++)
		if (m->peer_inbound[i] == handle)
			return 1;
	return 0;
}

/* --- send helpers --- */

int peer_send_out(facaded_t *m, int idx, const void *data, size_t len) {
	if (!m || !m->peers || idx < 0 || idx >= m->peer_count) return -1;
	facade_peer_t *p = &peers(m)[idx];
	if (!p->t || !p->t->client_ops) return -1;
	/* Allow send once CONNECT has been observed (connected set by caller). */
	if (!p->connected && !p->hello_sent) return -1;
	return p->t->client_ops->client_send(p->t, data, len);
}

int peer_send_in(facaded_t *m, int handle, const void *data, size_t len) {
	if (!m || !m->quic_srv || !m->quic_srv->server_ops) return -1;
	return m->quic_srv->server_ops->server_send(m->quic_srv, handle, data, len);
}

/* Prefer outbound[0]; else first authed inbound. */
static int peer_send_any(facaded_t *m, const void *data, size_t len) {
	int oi = peer_any_outbound(m);
	if (oi >= 0)
		return peer_send_out(m, oi, data, len);
	for (int i = 0; i < 8; i++)
		if (m->peer_inbound[i] >= 0)
			return peer_send_in(m, m->peer_inbound[i], data, len);
	return -1;
}

/* --- HELLO --- */

static int send_peer_hello(facaded_t *m, int (*sendfn)(facaded_t *, const void *, size_t)) {
	const char *psk = (m->config && m->config->quic_psk) ? m->config->quic_psk : "";
	msg_buf_t msg = msg_begin(CMD_HELLO, 0, 0);
	msg_append_str(&msg, "peer");
	msg_append_u8(&msg, 0); /* flags */
	msg_append_str(&msg, psk);
	int rc = sendfn(m, msg.data, msg.len);
	free(msg.data);
	return rc;
}

static int send_out_hello(facaded_t *m, const void *d, size_t l) {
	int i = peer_any_outbound(m);
	/* may not be marked connected yet — use first outbound with t */
	if (i < 0 && m->peers) {
		facade_peer_t *ps = peers(m);
		for (int j = 0; j < m->peer_count; j++)
			if (ps[j].is_outbound && ps[j].t) { i = j; break; }
	}
	if (i < 0) return -1;
	return peer_send_out(m, i, d, l);
}

void peer_on_out_connected(facaded_t *m, int idx) {
	if (!m || !m->peers || idx < 0) return;
	facade_peer_t *p = &peers(m)[idx];
	p->connected = 1;
	p->authed = 0;
	if (p->hello_sent) return;
	if (send_peer_hello(m, send_out_hello) == 0) {
		p->hello_sent = 1;
		log_info("PEER: HELLO sent to %s", p->uri ? p->uri : "?");
	}
}

int peer_handle_hello(facaded_t *m, int handle, const uint8_t *payload, uint16_t len) {
	if (!m || !payload || len < 2) return 0;
	uint16_t off = 0;
	const char *name = read_str(payload, len, &off);
	if (!name) return 0;
	int is_peer = (strcmp(name, "peer") == 0);
	free((char *)name);
	if (!is_peer) return 0;

	/* flags u8 + optional psk string */
	uint8_t flags = 0;
	if (off < len) flags = payload[off++];
	(void)flags;
	const char *psk = NULL;
	if (off < len)
		psk = read_str(payload, len, &off);

	/* N3 deny-by-default: empty quic_psk never opens the peer link.
	 * (Loopback without PSK is not special-cased — see network.md N3.) */
	const char *want = (m->config && m->config->quic_psk) ? m->config->quic_psk : "";
	int ok = 1;
	if (!want[0]) {
		log_warn("PEER: HELLO rejected — quic_psk empty (deny-by-default) handle=%d", handle);
		ok = 0;
	} else if (!psk || strcmp(psk, want) != 0) {
		log_warn("PEER: PSK mismatch from handle %d", handle);
		ok = 0;
	}
	free((char *)psk);
	if (!ok) return 1; /* consumed, rejected — never enters peer_inbound */

	/* Record inbound peer handle */
	int slot = -1;
	for (int i = 0; i < 8; i++) {
		if (m->peer_inbound[i] == handle) { slot = i; break; }
		if (m->peer_inbound[i] < 0 && slot < 0) slot = i;
	}
	if (slot >= 0)
		m->peer_inbound[slot] = handle;

	/* Adopt any pre-auth remote sessions bound to this handle */
	for (uint32_t i = 0; i < m->session_count; i++) {
		facade_session_t *s = &m->sessions[i];
		if (s->peer_role == 2 && s->peer_handle == handle)
			s->app_handle = handle;
	}

	msg_buf_t ack = msg_begin(CMD_OK_HELLO, 0, 0);
	msg_append_u32(&ack, 0);
	peer_send_in(m, handle, ack.data, ack.len);
	free(ack.data);
	log_info("PEER: inbound authenticated handle=%d", handle);
	return 1;
}

/* --- dial --- */

/* Dial (or redial) one outbound peer. Leaves slot in place on failure so
 * peer_poll_out can try again — demo topology is "A up, B starts later". */
static void peer_dial_slot(facade_peer_t *p) {
	if (!p || !p->uri || !p->t || !p->t->client_ops) return;
	const facade_client_ops_t *ops = p->t->client_ops;
	if (p->t->ctx && ops->client_destroy)
		ops->client_destroy(p->t);
	p->connected = 0;
	p->hello_sent = 0;
	p->authed = 0;
	p->next_dial = (long)time(NULL) + PEER_REDIAL_S;
	if (ops->client_connect(p->t, p->uri) != 0)
		log_debug("PEER: dial %s failed — retry in %ds", p->uri, PEER_REDIAL_S);
	else
		log_info("PEER: dialing %s", p->uri);
}

int peer_connect_all(facaded_t *m) {
	if (!m || !m->config || !m->config->peers || !m->config->peers[0])
		return 0;

	/* N3: no PSK → no outbound peer either (deny-by-default). */
	if (!m->config->quic_psk || !m->config->quic_psk[0]) {
		log_error("PEER: [peers] set but quic_psk empty — not dialing (deny-by-default)");
		return -1;
	}

	const facade_client_ops_t *ops = transport_client_ops("quic://127.0.0.1:1");
	if (!ops) {
		log_warn("PEER: no quic client ops (HAVE_QUIC off?) — ignoring [peers]");
		return 0;
	}

	/* count commas */
	const char *s = m->config->peers;
	int n = 1;
	for (; *s; s++) if (*s == ',') n++;
	if (n > FACADE_MAX_PEERS) n = FACADE_MAX_PEERS;

	m->peers = calloc((size_t)n, sizeof(facade_peer_t));
	if (!m->peers) return -1;
	m->peer_count = n;

	facade_peer_t *ps = peers(m);
	char buf[512];
	snprintf(buf, sizeof(buf), "%s", m->config->peers);
	int idx = 0;
	char *save = NULL;
	for (char *tok = strtok_r(buf, ",", &save); tok && idx < n; tok = strtok_r(NULL, ",", &save)) {
		while (*tok == ' ') tok++;
		if (!*tok) continue;
		ps[idx].uri = strdup(tok);
		ps[idx].is_outbound = 1;
		ps[idx].server_handle = -1;
		ps[idx].t = calloc(1, sizeof(*ps[idx].t));
		if (!ps[idx].t) { idx++; continue; }
		ps[idx].t->client_ops = ops;
		peer_dial_slot(&ps[idx]);
		idx++;
	}
	m->peer_count = idx;
	return 0;
}

void peer_shutdown(facaded_t *m) {
	if (!m) return;
	if (m->peers) {
		facade_peer_t *ps = peers(m);
		for (int i = 0; i < m->peer_count; i++) {
			if (ps[i].t) {
				if (ps[i].t->client_ops && ps[i].t->client_ops->client_destroy)
					ps[i].t->client_ops->client_destroy(ps[i].t);
				free(ps[i].t);
			}
			free(ps[i].uri);
		}
		free(m->peers);
		m->peers = NULL;
		m->peer_count = 0;
	}
	for (int i = 0; i < 8; i++) m->peer_inbound[i] = -1;
	for (int i = 0; i < 8; i++) m->peer_proxy_fds[i] = -1;
}

/* --- frame handlers --- */

/* A (role=1): peer sent FACE_READY — complete local surface → OK_SURFACE. */
static void on_peer_face_ready(facaded_t *m, uint16_t sid, uint8_t surfid) {
	facade_session_t *s = session_find(m, sid);
	if (!s || s->peer_role != 1) {
		log_warn("PEER: FACE_READY for unknown s%u", sid);
		return;
	}
	facade_surface_t *surf = surface_find_by_session(s, surfid);
	if (!surf) {
		log_warn("PEER: FACE_READY no surface s%u/%u", sid, surfid);
		return;
	}
	uint8_t st = sm_state(&surf->sm);
	log_info("PEER: FACE_READY s%u/%u state=%u", sid, surfid, st);
	if (st == SURFACE_WAITING_FACE) {
		sm_run(&surf->sm, SURFACE_EV_FACE_HELLO);
		sm_run(&surf->sm, SURFACE_EV_FACE_READY);
	} else if (st == SURFACE_WAITING_READY || st == SURFACE_REPLACING) {
		sm_run(&surf->sm, SURFACE_EV_FACE_READY);
	}
}

/* B (role=2): local face is ready — notify peer so A can OK_SURFACE. */
void peer_notify_face_ready(facaded_t *m, facade_session_t *s, uint8_t surfid) {
	if (!m || !s || s->peer_role != 2) return;
	msg_buf_t msg = msg_begin(CMD_FACE_READY, (uint16_t)s->peer_remote_id, surfid);
	peer_send_any(m, msg.data, msg.len);
	free(msg.data);
}

/* A (role=1): forward app FACE_VAR/FACE_SIGNAL over peer. */
int peer_forward_app_data(facaded_t *m, facade_session_t *s, uint8_t cmd,
    uint8_t surfid, const uint8_t *payload, uint16_t plen) {
	if (!m || !s || s->peer_role != 1) return -1;
	msg_buf_t msg = msg_begin(cmd, (uint16_t)s->peer_remote_id ? (uint16_t)s->peer_remote_id : (uint16_t)s->id, surfid);
	/* Wire session on peer is the remote id for A→B (B created s with matching id) */
	msg.data[1] = (uint8_t)(s->id & 0xFF);
	msg.data[2] = (uint8_t)(s->id >> 8);
	if (plen) {
		uint8_t *tmp = realloc(msg.data, msg.len + plen);
		if (tmp) {
			memcpy(tmp + msg.len, payload, plen);
			msg.data = tmp;
			msg.len += plen;
		}
	}
	int rc = peer_send_any(m, msg.data, msg.len);
	free(msg.data);
	return rc;
}

/* A (role=1): send built NEW_SURFACE to peer instead of local face. */
int peer_send_tree(facaded_t *m, facade_session_t *s, const void *data, size_t len) {
	if (!m || !s || s->peer_role != 1) return -1;
	return peer_send_any(m, data, len);
}

/* role=1: local app died — remote face must drop the window.
 * Wire session id = local s->id (same convention as peer_forward_app_data);
 * the far side adopted that id when NEW_SURFACE landed. */
void peer_notify_close(facaded_t *m, facade_session_t *s, uint8_t surfid,
                       uint8_t reason) {
	if (!m || !s || s->peer_role != 1) return;
	msg_buf_t msg = msg_begin(CMD_CLOSE, (uint16_t)s->id, surfid);
	msg_append_u8(&msg, reason);
	int rc = peer_send_any(m, msg.data, msg.len);
	log_info("PEER: CMD_CLOSE s%u/%u reason=%u → peer rc=%d",
	         s->id, surfid, reason, rc);
	free(msg.data);
}

/* A: local surface waiting on remote face — send FACE_READY marker no-op;
 * readiness arrives from peer via on_peer_face_ready. */
void peer_notify_local_ready_wait(facaded_t *m, facade_session_t *s) {
	(void)m; (void)s;
}

/* B: stash NEW_SURFACE and spawn local face for remote app. */
static void on_peer_new_surface(facaded_t *m, int peer_handle,
    uint16_t sid, uint8_t surfid, const uint8_t *frame, uint16_t flen) {
	if (peer_handle < 0) {
		log_warn("PEER: NEW_SURFACE without inbound handle");
		return;
	}
	/* N3: B deny-by-default — empty share refuses inbound surfaces.
	 * App-name match stays A-side (NEW_SURFACE carries no app name). */
	if (!m->config || !m->config->share || !m->config->share[0]) {
		log_warn("PEER: NEW_SURFACE rejected s%u — share list empty (deny-by-default)", sid);
		return;
	}
	facade_session_t *s = session_find(m, sid);
	if (!s) {
		s = session_alloc(m);
		if (!s) return;
		/* Prefer matching peer session id when free */
		if (s->id != sid) {
			int taken = 0;
			for (uint32_t i = 0; i < m->session_count; i++)
				if (m->sessions[i].id == sid && &m->sessions[i] != s)
					taken = 1;
			if (!taken) s->id = sid;
			if (m->next_session_id <= sid) m->next_session_id = sid + 1;
		}
		s->peer_role = 2;
		s->peer_handle = peer_handle;
		s->peer_remote_id = sid;
		s->app_handle = peer_handle; /* non-zero for session_find */
		s->app_name = strdup("peer-app");
		s->app_identity = strdup("peer");
		s->face_type = m->default_face ? strdup(m->default_face) : NULL;
		log_info("PEER: remote session s%u from handle %d", s->id, peer_handle);
	} else {
		s->peer_role = 2;
		s->peer_handle = peer_handle;
		s->peer_remote_id = sid;
	}

	facade_surface_t *surf = surface_find_by_session(s, surfid);
	if (!surf) {
		surf = surface_alloc(s);
		if (!surf) return;
		s->next_surface_id = (uint8_t)(surfid ? surfid : 1);
		surf->id = surfid;
		if (s->next_surface_id <= surfid) s->next_surface_id = (uint8_t)(surfid + 1);
		if (!surf->face_type && s->face_type)
			surf->face_type = strdup(s->face_type);
		/* Stash full NEW_SURFACE frame for FACE_HELLO delivery */
		free(surf->peer_tree);
		surf->peer_tree = malloc(flen);
		if (surf->peer_tree) {
			memcpy(surf->peer_tree, frame, flen);
			surf->peer_tree_len = flen;
		}
		/* Spawn local face (same path as local REGISTER). */
		if (!face_find(m, surf->face_type ? surf->face_type : m->default_face)) {
			sm_run(&surf->sm, SURFACE_EV_REGISTER);
		} else {
			sm_run(&surf->sm, SURFACE_EV_FACE_REUSE);
		}
		return;
	}

	/* Existing surface: replace stash and re-send if already waiting */
	free(surf->peer_tree);
	surf->peer_tree = malloc(flen);
	if (surf->peer_tree) {
		memcpy(surf->peer_tree, frame, flen);
		surf->peer_tree_len = flen;
	}
	uint8_t st = sm_state(&surf->sm);
	if (st == SURFACE_WAITING_READY || st == SURFACE_RUNNING) {
		/* Face already up — push tree now */
		facade_face_t *f = (surf->face_idx < m->face_count) ? &m->faces[surf->face_idx] : NULL;
		if (f && f->face_handle >= 0 && surf->peer_tree)
			ipc_server_send(m->face_srv, f->face_handle,
			    surf->peer_tree, surf->peer_tree_len);
	}
}

/* FACE_VAR / FACE_SIGNAL from peer → local destination. */
static void on_peer_data(facaded_t *m, uint8_t cmd, uint16_t sid, uint8_t surfid,
    const uint8_t *payload, uint16_t plen) {
	facade_session_t *s = session_find(m, sid);
	if (!s) {
		log_warn("PEER: data cmd=0x%02x for unknown s%u", cmd, sid);
		return;
	}

	msg_buf_t msg = msg_begin(cmd, (uint16_t)s->id, surfid);
	if (plen) {
		uint8_t *tmp = realloc(msg.data, msg.len + plen);
		if (tmp) {
			memcpy(tmp + msg.len, payload, plen);
			msg.data = tmp;
			msg.len += plen;
		}
	}

	if (s->peer_role == 1) {
		/* App is local — deliver on bind socket (app receives FACE_VAR there). */
		msg_send(m->bind_srv, s->app_handle, &msg);
		return;
	}

	/* role=2: face is local. App→face arrives as FACE_VAR/FACE_SIGNAL from peer;
	 * face expects CMD_VAR_SET / CMD_SIGNAL_SEND on the facaded channel. */
	uint8_t to_face = (cmd == CMD_FACE_VAR) ? CMD_VAR_SET :
	                  (cmd == CMD_FACE_SIGNAL) ? CMD_SIGNAL_SEND : cmd;
	facade_surface_t *surf = surface_find_by_session(s, surfid);
	int face_h = -1;
	if (surf && surf->face_idx < m->face_count)
		face_h = m->faces[surf->face_idx].face_handle;
	if (face_h >= 0) {
		msg_buf_t fmsg = msg_begin(to_face, (uint16_t)s->id, surfid);
		if (plen) {
			uint8_t *tmp = realloc(fmsg.data, fmsg.len + plen);
			if (tmp) {
				memcpy(tmp + fmsg.len, payload, plen);
				fmsg.data = tmp;
				fmsg.len += plen;
			}
		}
		msg_send(m->face_srv, face_h, &fmsg);
	} else {
		free(msg.data);
		log_warn("PEER: no local face for s%u data", sid);
	}
}

void peer_handle_frame(facaded_t *m, int inbound_handle, const uint8_t *data, uint16_t len) {
	if (!m || !data || len < WIRE_HEADER_SIZE) return;
	uint8_t cmd = data[0];
	if (cmd == CMD_EXPANDED) {
		log_warn("PEER: expanded frame (sasquatch), not mine");
		return;
	}
	if (cmd == CMD_RELAY) {
		log_warn("PEER: relay frame (dexterity), not mine");
		return;
	}
	if (cmd >= 0xE0) {
		log_error("PEER: private/unassigned cmd 0x%02X "
		          "(zone 0xE0-0xFE is unowned)", cmd);
		return;
	}
	uint16_t sid = unpack_u16(data + 1);
	uint8_t surfid = data[3];
	const uint8_t *payload = data + WIRE_HEADER_SIZE;
	uint16_t plen = len - WIRE_HEADER_SIZE;

	/* HELLO consumed before peer_handle_frame (inbound) or ignored outbound */
	if (cmd == CMD_HELLO) {
		if (inbound_handle >= 0)
			peer_handle_hello(m, inbound_handle, payload, plen);
		return;
	}
	if (cmd == CMD_OK_HELLO) {
		log_info("PEER: OK_HELLO from peer (s%u)", sid);
		/* Outbound (handle=-1): mark authed so share→peer may proceed. */
		if (inbound_handle < 0 && m->peers) {
			facade_peer_t *ps = peers(m);
			for (int i = 0; i < m->peer_count; i++)
				if (ps[i].is_outbound && ps[i].hello_sent)
					ps[i].authed = 1;
		}
		return;
	}

	log_debug("PEER: frame cmd=0x%02x s%u/%u handle=%d", cmd, sid, surfid, inbound_handle);

	switch (cmd) {
	case CMD_NEW_SURFACE:
		on_peer_new_surface(m, inbound_handle, sid, surfid, data, len);
		break;
	case CMD_FACE_READY:
		on_peer_face_ready(m, sid, surfid);
		break;
	case CMD_FACE_VAR:
	case CMD_FACE_SIGNAL:
		on_peer_data(m, cmd, sid, surfid, payload, plen);
		break;
	case CMD_CLOSE:
		/* Remote side closed — tear down local face session. */
		{
			facade_session_t *s = session_find(m, sid);
			if (s && s->peer_role == 2) {
				facade_surface_t *surf = surface_find_by_session(s, surfid);
				if (surf)
					lifecycle_surface_teardown(m, s, surf, TEARDOWN_APP_CLOSE);
			}
		}
		break;
	default:
		log_debug("PEER: unhandled cmd 0x%02x", cmd);
		break;
	}
}

/* --- poll outbound clients --- */

void peer_poll_out(facaded_t *m) {
	if (!m || !m->peers) return;
	facade_peer_t *ps = peers(m);
	long now = (long)time(NULL);
	for (int i = 0; i < m->peer_count; i++) {
		if (!ps[i].is_outbound || !ps[i].t || !ps[i].t->client_ops) continue;
		/* Redial: A can outlive a down peer (human starts B mid-tour). */
		if (!ps[i].connected && !ps[i].authed && now >= ps[i].next_dial) {
			peer_dial_slot(&ps[i]);
			continue;
		}
		const facade_client_ops_t *ops = ps[i].t->client_ops;
		int fd = ops->client_get_event_fd(ps[i].t);
		if (fd < 0) continue;
		struct pollfd pfd = { .fd = fd, .events = POLLIN };
		while (poll(&pfd, 1, 0) > 0) {
			ipc_event_t *evt = ops->client_read_event(ps[i].t);
			if (!evt) break;
			switch (evt->type) {
			case IPC_EVENT_CONNECT:
				log_info("PEER: connected %s", ps[i].uri ? ps[i].uri : "?");
				peer_on_out_connected(m, i);
				break;
			case IPC_EVENT_MSG:
				peer_handle_frame(m, -1, (const uint8_t *)evt->data,
				    (uint16_t)evt->len);
				break;
			case IPC_EVENT_DISCONNECT:
				log_warn("PEER: disconnected %s", ps[i].uri ? ps[i].uri : "?");
				ps[i].connected = 0;
				ps[i].hello_sent = 0;
				ps[i].authed = 0;
				ps[i].next_dial = now + PEER_REDIAL_S;
				break;
			}
			ipc_event_free(evt);
			if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))
				break;
		}
	}
}

/* --- proxy: local face app-channel ↔ peer (face→app vars) --- */

/* Drop one proxy slot (face replaced / session teardown). */
static void peer_proxy_drop(facaded_t *m, int slot) {
	if (!m || slot < 0 || slot >= 8) return;
	if (facade_peer_proxy_cli[slot]) {
		ipc_client_destroy(facade_peer_proxy_cli[slot]);
		facade_peer_proxy_cli[slot] = NULL;
	}
	m->peer_proxy_fds[slot] = -1;
	m->peer_proxy_sess[slot] = 0;
}

int peer_proxy_connect(facaded_t *m, facade_session_t *s, const char *face_listen_uri) {
	if (!m || !s || !face_listen_uri || !face_listen_uri[0]) return -1;
	/* Only for remote-app sessions */
	if (s->peer_role != 2) return 0;

	/* FACE_HELLO after take/face-switch carries a NEW listen URI. An old
	 * proxy left in the slot keeps pointing at the dead face — new face
	 * never sees app_count>0 (set/signal: "app not connected"). Always
	 * drop any existing proxy for this session before reconnecting. */
	int slot = -1;
	for (int i = 0; i < 8; i++) {
		if (m->peer_proxy_fds[i] >= 0 && m->peer_proxy_sess[i] == (int)s->id) {
			log_info("PEER: proxy refresh drop slot=%d s%u (face URI change)",
			         i, s->id);
			if (s->proxy_handle == i)
				s->proxy_handle = -1;
			peer_proxy_drop(m, i);
		}
		if (m->peer_proxy_fds[i] < 0 && slot < 0) slot = i;
	}
	if (slot < 0) {
		log_warn("PEER: proxy slots full");
		return -1;
	}

	ipc_client_t *cli = ipc_client_connect(face_listen_uri);
	if (!cli) {
		log_error("PEER: proxy connect %s failed", face_listen_uri);
		return -1;
	}
	m->peer_proxy_fds[slot] = ipc_client_get_event_fd(cli);
	m->peer_proxy_sess[slot] = (int)s->id;
	facade_peer_proxy_cli[slot] = cli;
	s->proxy_handle = slot;

	log_info("PEER: proxy to face %s for s%u slot=%d", face_listen_uri, s->id, slot);
	return 0;
}

void peer_proxy_poll(facaded_t *m) {
	if (!m) return;
	for (int i = 0; i < 8; i++) {
		if (m->peer_proxy_fds[i] < 0 || !facade_peer_proxy_cli[i]) continue;
		struct pollfd pfd = { .fd = m->peer_proxy_fds[i], .events = POLLIN };
		while (poll(&pfd, 1, 0) > 0) {
			ipc_event_t *evt = ipc_client_read_event(facade_peer_proxy_cli[i]);
			if (!evt) break;
			if (evt->type == IPC_EVENT_MSG && evt->len >= WIRE_HEADER_SIZE) {
				const uint8_t *p = (const uint8_t *)evt->data;
				uint8_t cmd = p[0];
				if (cmd == CMD_EXPANDED) {
					log_warn("PEER: proxy expanded frame (sasquatch), not mine");
				} else if (cmd == CMD_RELAY) {
					log_warn("PEER: proxy relay frame (dexterity), not mine");
				} else if (cmd >= 0xE0) {
					/* Same rule as dispatch sites: stock broker never
					 * forwards private-range cmds. Loud so a non-connect
					 * on a complex network has a reason in the logs. */
					log_error("PEER: proxy private/unassigned cmd 0x%02X "
					          "(zone 0xE0-0xFE is unowned)", cmd);
				} else if (cmd == CMD_FACE_VAR || cmd == CMD_FACE_SIGNAL) {
					/* Rewrite session id to peer's remote id */
					facade_session_t *s = NULL;
					for (uint32_t j = 0; j < m->session_count; j++)
						if (m->sessions[j].proxy_handle == i ||
						    m->sessions[j].id == (uint32_t)m->peer_proxy_sess[i])
							s = &m->sessions[j];
					uint16_t wire_sid = s ? (uint16_t)s->peer_remote_id : unpack_u16(p + 1);
					uint8_t buf[2048];
					size_t n = evt->len < sizeof(buf) ? evt->len : sizeof(buf);
					memcpy(buf, p, n);
					buf[1] = (uint8_t)(wire_sid & 0xFF);
					buf[2] = (uint8_t)(wire_sid >> 8);
					peer_send_any(m, buf, n);
					log_debug("PEER: proxy fwd cmd=0x%02x s%u", cmd, wire_sid);
				}
			} else if (evt->type == IPC_EVENT_DISCONNECT) {
				log_info("PEER: proxy disconnect slot=%d", i);
				ipc_client_destroy(facade_peer_proxy_cli[i]);
				facade_peer_proxy_cli[i] = NULL;
				m->peer_proxy_fds[i] = -1;
				m->peer_proxy_sess[i] = 0;
			}
			ipc_event_free(evt);
			if (pfd.revents & (POLLERR | POLLHUP))
				break;
		}
	}
}

#endif /* HAVE_QUIC */
