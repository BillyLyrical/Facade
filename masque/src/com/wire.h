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

/* --- Message types (BIND socket: App ↔ MASQUED) --- */
#define MSG_HELLO           1
#define MSG_REGISTER        2
#define MSG_BLUEPRINT_TEXT  3
#define MSG_QUIT            4
#define MSG_SHUTDOWN        5

#define MSG_OK_GET_READY    10
#define MSG_OK_SURFACE      11
#define MSG_ERROR           12
#define MSG_FACE_CRASHED    13

/* --- Message types (FACE socket: FACE ↔ MASQUED) --- */
#define MSG_FACE_HELLO      20
#define MSG_FACE_READY      21
#define MSG_FACE_SIGNAL     22
#define MSG_FACE_VAR        23
#define MSG_FACE_LOG        24
#define MSG_FACE_DIED       25

#define MSG_INIT            30
#define MSG_NEW_SURFACE     31
#define MSG_CLOSE_SURFACE   32
#define MSG_FACE_VAR_SET    33
#define MSG_FACE_SIGNAL_SEND 34
#define MSG_CONFIG          35

#define MSG_RECONNECT       40  /* masqued → app: swap facade URI */

/* --- Stylesheet dialects --- */
#define STYLE_DIALECT_NONE      0
#define STYLE_DIALECT_MASQUE_KV 1
#define STYLE_DIALECT_CSS       2
#define STYLE_DIALECT_QSS       3
#define STYLE_DIALECT_COUNT     4

/* --- Admin commands (BIND socket, admin-only) --- */
#define MSG_CMD_ADD_BLUEPRINT      50
#define MSG_CMD_REMOVE_BLUEPRINT   51
#define MSG_CMD_SAVE_BLUEPRINT     52
#define MSG_CMD_ADD_FACADE         53
#define MSG_CMD_REMOVE_FACADE      54
#define MSG_CMD_SET_DEFAULT_FACADE 55
#define MSG_CMD_SET_PREF           56
#define MSG_CMD_REGISTER_LOGIC     57
#define MSG_CMD_REMOVE_LOGIC       58
#define MSG_CMD_ADD_TRANSLATION    59
#define MSG_CMD_SET_LANGUAGE       60
#define MSG_CMD_CLEAR_CACHE        61
#define MSG_CMD_IMPORT_I18N        62
#define MSG_CMD_SET_FONT           63
#define MSG_CMD_SWITCH_FACADE      64  /* admin → masqued: swap facade */
#define MSG_CMD_RELOAD_BLUEPRINT   65  /* admin → masqued: re-send tree */

/* --- Admin responses (BIND socket) --- */
#define MSG_STATE_BLUEPRINTS  70
#define MSG_STATE_FACADES     71
#define MSG_STATE_LOGICS      72
#define MSG_STATE_PREFS       73
#define MSG_CMD_ACK           74
#define MSG_STATE_REFRESH     75
#define MSG_STATE_LANGUAGES   76
#define MSG_STATE_TRANSLATIONS 77
#define MSG_STATE_FONTS       78

/* --- Flags --- */
#define HELLO_FLAG_ADMIN  0x01

#endif /* MASQUE_WIRE_H */
