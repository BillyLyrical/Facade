#ifndef MASQUE_WIRE_H
#define MASQUE_WIRE_H

#include <stdint.h>

/*
 * Wire format types shared across all Masque components.
 * This is the single source of truth for protocol constants.
 *
 * Wire format:
 *   Messages: [uint8 msg_type] [uint16 surface_id] [payload...]
 *   Strings:  [uint16 len] [char[] data]
 *   Integers: little-endian
 */

/* --- Value type tags --- */
#define TAG_END          0
#define TAG_STRING       1
#define TAG_INT          2
#define TAG_FLOAT        3
#define TAG_BOOL         4

/* Binding tags (parser only, negative = Var binding) */
#define TAG_BIND_STRING -1
#define TAG_BIND_INT    -2
#define TAG_BIND_FLOAT  -3
#define TAG_BIND_BOOL   -4

/* --- App ↔ MASQUED (BIND socket) --- */
#define MSG_HELLO           1   /* app → broker: identify, get session_id */
#define MSG_REGISTER        2   /* app → broker: register blueprint, create surface */
#define MSG_BLUEPRINT_TEXT  3   /* (legacy, unused) */
#define MSG_QUIT            4   /* app → broker: close session and all surfaces */
#define MSG_SHUTDOWN        5   /* app → broker: shut down masqued */

#define MSG_OK_GET_READY    10  /* broker → app: session_id, ready for REGISTER */
#define MSG_OK_SURFACE      11  /* broker → app: surface created, here's the face URI */
#define MSG_ERROR           12  /* broker → app: error message */
#define MSG_FACE_CRASHED    13  /* broker → app: facade process died */

/* --- FACE ↔ MASQUED (FACE socket) --- */
#define MSG_FACE_HELLO      20  /* face → broker: identify session, provide listen URI */
#define MSG_FACE_READY      21  /* face → broker: tree rendered, ready for signals */
#define MSG_FACE_SIGNAL     22  /* face → broker: user interaction (button click, etc.) */
#define MSG_FACE_VAR        23  /* face → broker: widget state update */
#define MSG_FACE_LOG        24  /* face → broker: log message */
#define MSG_FACE_DIED       25  /* (legacy, unused) */

#define MSG_INIT            30  /* broker → face: initialize with session config */
#define MSG_NEW_SURFACE     31  /* broker → face: here's a widget tree to render */
#define MSG_CLOSE_SURFACE   32  /* bidirectional: destroy a surface's widget tree */
#define MSG_CLOSE_ACK       33  /* broker → face: close confirmed, safe to exit */
#define MSG_FACE_VAR_SET    34  /* broker → face: update a widget's var binding */
#define MSG_FACE_SIGNAL_SEND 35 /* broker → face: inject a signal into the facade */
#define MSG_CONFIG          36  /* broker → face: stylesheet or config update */

#define MSG_RECONNECT       40  /* broker → app: facade swapped, here's new URI */

/* --- Stylesheet dialects --- */
#define STYLE_DIALECT_NONE      0  /* no stylesheet */
#define STYLE_DIALECT_MASQUE_KV 1  /* key = value lines */
#define STYLE_DIALECT_CSS       2  /* standard CSS */
#define STYLE_DIALECT_QSS       3  /* Qt StyleSheet */
#define STYLE_DIALECT_COUNT     4  /* number of dialects */

/* --- Admin commands (app → broker, admin-only) --- */
#define MSG_CMD_ADD_BLUEPRINT      50  /* register a blueprint in the store */
#define MSG_CMD_REMOVE_BLUEPRINT   51  /* remove a blueprint from the store */
#define MSG_CMD_SAVE_BLUEPRINT     52  /* save blueprint text to file */
#define MSG_CMD_ADD_FACADE         53  /* register a facade binary */
#define MSG_CMD_REMOVE_FACADE      54  /* remove a facade registration */
#define MSG_CMD_SET_DEFAULT_FACADE 55  /* set the default facade for all sessions */
#define MSG_CMD_SET_PREF           56  /* set a facade preference (key=value) */
#define MSG_CMD_REGISTER_LOGIC     57  /* bind app name to blueprint + facade */
#define MSG_CMD_REMOVE_LOGIC       58  /* remove an app-to-facade binding */
#define MSG_CMD_ADD_TRANSLATION    59  /* add an i18n translation entry */
#define MSG_CMD_SET_LANGUAGE       60  /* set default language for a facade */
#define MSG_CMD_CLEAR_CACHE        61  /* clear cached blueprints/i18n */
#define MSG_CMD_IMPORT_I18N        62  /* import translations from .i18n files */
#define MSG_CMD_SET_FONT           63  /* set a font preference */
#define MSG_CMD_SWITCH_FACADE      64  /* swap all sessions to a different facade */
#define MSG_CMD_RELOAD_BLUEPRINT   65  /* re-parse and re-send tree to all facades */
#define MSG_CMD_CLOSE_SURFACE      66  /* forcibly close any surface by id */

/* --- Admin state responses (broker → app) --- */
#define MSG_STATE_BLUEPRINTS  70  /* list of registered blueprints */
#define MSG_STATE_FACADES     71  /* list of registered facades */
#define MSG_STATE_LOGICS      72  /* list of app-to-facade bindings */
#define MSG_STATE_PREFS       73  /* facade preferences */
#define MSG_CMD_ACK           74  /* command acknowledgement (ok/fail + message) */
#define MSG_STATE_REFRESH     75  /* trigger refresh of all state */
#define MSG_STATE_LANGUAGES   76  /* list of available languages */
#define MSG_STATE_TRANSLATIONS 77 /* list of translation entries */
#define MSG_STATE_FONTS       78  /* list of installed fonts */
#define MSG_STATE_SESSIONS    79  /* list of active sessions with surface counts */

/* --- Flags --- */
#define HELLO_FLAG_ADMIN  0x01  /* HELLO flag: this app has admin privileges */

#endif /* MASQUE_WIRE_H */
