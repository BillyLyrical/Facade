#ifndef FACADE_PEER_H
#define FACADE_PEER_H

/* N2: broker ↔ broker peer link (see facade/doc/network.md).
 * Outbound dials from [peers] peer=; inbound auth on quic_listen.
 * Share bridge: NEW_SURFACE / FACE_READY / FACE_VAR / FACE_SIGNAL. */

#include "facaded.h"

#define FACADE_MAX_PEERS 4

typedef struct {
	char *uri;                 /* outbound dial URI (quic://…) */
	facade_transport_t *t;     /* client transport; NULL if unused */
	int  connected;
	int  hello_sent;
	int  authed;               /* OK_HELLO seen — share path waits on this */
	/* Inbound: quic server handle after peer HELLO+PSK. -1 = none. */
	int  server_handle;
	int  is_outbound;
	/* Earliest time to redial after a miss/drop. A starts before B in the
	 * demo (human starts broker B later) — without this the share path
	 * never arms. */
	long next_dial;
} facade_peer_t;

/* Dial every [peers] peer= URI. No-op if none / no HAVE_QUIC. */
int  peer_connect_all(facaded_t *m);
void peer_shutdown(facaded_t *m);

/* 1 if app_name may cross (share = * or name in list). */
int  peer_share_allowed(facaded_t *m, const char *app_name);

/* First connected outbound peer; -1 if none. */
int  peer_any_outbound(facaded_t *m);

/* Send raw wire frame on outbound peer idx (takes ownership of data via free after send). */
int  peer_send_out(facaded_t *m, int idx, const void *data, size_t len);

/* Send on inbound peer server_handle. */
int  peer_send_in(facaded_t *m, int handle, const void *data, size_t len);

/* 1 if this quic server handle is an authenticated peer. */
int  peer_is_inbound(facaded_t *m, int handle);

/* Poll/drain outbound peer client events (call from facaded_poll). */
void peer_poll_out(facaded_t *m);

/* Handle one frame on a peer connection (inbound handle or outbound idx). */
void peer_handle_frame(facaded_t *m, int inbound_handle, const uint8_t *data, uint16_t len);

/* CMD_HELLO from quic (peer auth). Returns 1 if consumed as peer hello. */
int  peer_handle_hello(facaded_t *m, int handle, const uint8_t *payload, uint16_t len);

/* Outbound CONNECT: send peer HELLO with PSK. */
void peer_on_out_connected(facaded_t *m, int idx);

/* After local face FACE_HELLO for a remote-app session: open proxy to face. */
int  peer_proxy_connect(facaded_t *m, facade_session_t *s, const char *face_listen_uri);

/* Drain proxy app connections (face → peer). */
void peer_proxy_poll(facaded_t *m);

/* role=2: local FACE_READY → notify peer (A completes OK_SURFACE). */
void peer_notify_face_ready(facaded_t *m, facade_session_t *s, uint8_t surfid);

/* role=1: forward app FACE_VAR/FACE_SIGNAL over peer. */
int  peer_forward_app_data(facaded_t *m, facade_session_t *s, uint8_t cmd,
                           uint8_t surfid, const uint8_t *payload, uint16_t plen);

/* role=1: send built NEW_SURFACE frame to peer (replaces face_srv send). */
int  peer_send_tree(facaded_t *m, facade_session_t *s, const void *data, size_t len);

/* role=1: app-side surface dying — ship CMD_CLOSE so the peer (role=2)
 * can drop its local face window. Without this the remote veneer stays
 * up after quit (face_send_close is a no-op: stub face_pid=0). */
void peer_notify_close(facaded_t *m, facade_session_t *s, uint8_t surfid,
                       uint8_t reason);

#endif /* FACADE_PEER_H */
