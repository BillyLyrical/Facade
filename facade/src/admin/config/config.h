#ifndef FACADE_CONFIG_H
#define FACADE_CONFIG_H

typedef struct {
	/* broker */
	char *listen_uri;
	char *face_uri;
	char *db_path;
	char *blueprint_dir;
	/* auth */
	char *login;
	char *password;
	/* admin access */
	char *admin_list;
	/* face */
	char *face_default;
	char *font_path;
	int   font_size;
	/* lifecycle (Phase 6) */
	int   close_grace_ms;   /* app response window for close; default 5000 */
	int   prompt_grace_ms;  /* user reopen-prompt window; default 30000 */
	int   face_kill_ms;     /* idle face SIGKILL delay; default 20000 */
	/* raw [face] key=value pairs as facade-kv stylesheet text */
	char *face_style;
	/* transport (QUIC) */
	char *quic_listen;   /* e.g. "quic://0.0.0.0:4433" */
	char *quic_cert;     /* TLS cert file path */
	char *quic_key;      /* TLS key file path */
	char *quic_psk;      /* pre-shared key for auth */
	/* peers (N2 broker↔broker) — [peers] section */
	char *peers;         /* comma-separated peer URIs (quic://host:port) */
	char *share;         /* app names or "*" — sessions allowed to cross */
} facade_config_t;

facade_config_t *config_load(const char *path);
void             config_free(facade_config_t *cfg);
const char      *config_get(facade_config_t *cfg, const char *section, const char *key);
int              config_admin_allowed(facade_config_t *cfg, const char *logic_name);
const char      *facade_home(void);

#endif /* FACADE_CONFIG_H */
