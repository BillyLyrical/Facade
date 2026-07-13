#ifndef MASQUE_CONFIG_H
#define MASQUE_CONFIG_H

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
	/* facade */
	char *facade_default;
	char *font_path;
	int   font_size;
	/* raw [facade] key=value pairs as masque-kv stylesheet text */
	char *facade_style;
	/* transport (QUIC) */
	char *quic_listen;   /* e.g. "quic://0.0.0.0:4433" */
	char *quic_cert;     /* TLS cert file path */
	char *quic_key;      /* TLS key file path */
	char *quic_psk;      /* pre-shared key for auth */
} masque_config_t;

masque_config_t *config_load(const char *path);
void             config_free(masque_config_t *cfg);
const char      *config_get(masque_config_t *cfg, const char *section, const char *key);
int              config_admin_allowed(masque_config_t *cfg, const char *logic_name);
const char      *masque_home(void);

#endif /* MASQUE_CONFIG_H */
