/* bind_crossapp.c */
/* Cross-app communication — app-side API */

#include "bind_internal.h"
#include "../log.h"
#include <stdlib.h>
#include <string.h>

/* --- Declare exposed/accepted vars --- */

int masque_bind_declare_exposed(masque_bind_t *b, const char *var_name) {
	if (!b || !b->conn || !var_name) return MASQUE_BIND_ERR_CONN;

	uint32_t extra_len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &extra_len, var_name) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }

	uint32_t msg_len = 0;
	uint8_t *msg = bind_build_msg(CMD_ADMIN, SUB_DECLARE_EXPOSED, 0, 0, 0, 0, 0,
	                              extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return MASQUE_BIND_ERR_NOMEM;

	pthread_mutex_lock(&b->send_lock);
	int rc = ipc_client_send(b->conn, msg, msg_len);
	pthread_mutex_unlock(&b->send_lock);
	free(msg);
	return rc == 0 ? 0 : MASQUE_BIND_ERR_SEND;
}

int masque_bind_declare_accepted(masque_bind_t *b, const char *var_name) {
	if (!b || !b->conn || !var_name) return MASQUE_BIND_ERR_CONN;

	uint32_t extra_len = 0;
	uint8_t *extra = NULL;
	if (bind_append_str(&extra, &extra_len, var_name) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }

	uint32_t msg_len = 0;
	uint8_t *msg = bind_build_msg(CMD_ADMIN, SUB_DECLARE_ACCEPTED, 0, 0, 0, 0, 0,
	                              extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return MASQUE_BIND_ERR_NOMEM;

	pthread_mutex_lock(&b->send_lock);
	int rc = ipc_client_send(b->conn, msg, msg_len);
	pthread_mutex_unlock(&b->send_lock);
	free(msg);
	return rc == 0 ? 0 : MASQUE_BIND_ERR_SEND;
}

int masque_bind_query_targets(masque_bind_t *b) {
	if (!b || !b->conn) return MASQUE_BIND_ERR_CONN;

	uint32_t msg_len = 0;
	uint8_t *msg = bind_build_msg(CMD_STATE, SUB_STATE_SESSIONS, 0, 0, 0, 0, 0,
	                              NULL, 0, &msg_len);
	if (!msg) return MASQUE_BIND_ERR_NOMEM;

	pthread_mutex_lock(&b->send_lock);
	int rc = ipc_client_send(b->conn, msg, msg_len);
	pthread_mutex_unlock(&b->send_lock);
	free(msg);
	return rc == 0 ? 0 : MASQUE_BIND_ERR_SEND;
}

/* --- Send cross-app messages (via masqued relay) --- */

static int send_crossapp(masque_bind_t *b, uint8_t sub,
                         int32_t target_session, const char *name,
                         uint8_t type, const void *val) {
	if (!b || !b->conn) return MASQUE_BIND_ERR_CONN;

	uint32_t extra_len = 0;
	uint8_t *extra = NULL;

	if (name) {
		if (bind_append_str(&extra, &extra_len, name) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
	}
	if (type != 0) {
		if (bind_append_u8(&extra, &extra_len, type) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
		if (val) {
			if (bind_append_value(&extra, &extra_len, type, val) < 0) { free(extra); return MASQUE_BIND_ERR_NOMEM; }
		}
	}

	uint32_t msg_len = 0;
	uint8_t *msg = bind_build_msg(CMD_CROSSAPP, sub, target_session, 0, 0, 0, 0,
	                              extra, extra_len, &msg_len);
	free(extra);
	if (!msg) return MASQUE_BIND_ERR_NOMEM;

	pthread_mutex_lock(&b->send_lock);
	int rc = ipc_client_send(b->conn, msg, msg_len);
	pthread_mutex_unlock(&b->send_lock);
	free(msg);
	return rc == 0 ? 0 : MASQUE_BIND_ERR_SEND;
}

int masque_bind_crossapp_connect(masque_bind_t *b, uint32_t target_session) {
	return send_crossapp(b, SUB_CROSSAPP_CONNECT, (int32_t)target_session, NULL, 0, NULL);
}

int masque_bind_crossapp_var_get(masque_bind_t *b, uint32_t target_session,
                                 const char *var_name) {
	return send_crossapp(b, SUB_CROSSAPP_VAR_GET, (int32_t)target_session, var_name, 0, NULL);
}

int masque_bind_crossapp_var_set(masque_bind_t *b, uint32_t target_session,
                                 const char *var_name, uint8_t type, const void *val) {
	return send_crossapp(b, SUB_CROSSAPP_VAR_SET, (int32_t)target_session, var_name, type, val);
}

int masque_bind_crossapp_signal(masque_bind_t *b, uint32_t target_session,
                                const char *name, uint8_t type, const void *val) {
	return send_crossapp(b, SUB_CROSSAPP_SIGNAL, (int32_t)target_session, name, type, val);
}

/* --- Cross-app callback --- */

int masque_bind_on_crossapp(masque_bind_t *b, masque_signal_fn fn, void *ud) {
	if (!b) return MASQUE_BIND_ERR_CONN;
	pthread_mutex_lock(&b->recv_lock);
	b->on_crossapp = fn;
	b->crossapp_ud = ud;
	pthread_mutex_unlock(&b->recv_lock);
	return 0;
}
