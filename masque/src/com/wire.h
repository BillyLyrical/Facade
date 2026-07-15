#ifndef MASQUE_WIRE_H
#define MASQUE_WIRE_H

#include <stdint.h>

/*
 * Wire format types shared across all Masque components.
 * This is the single source of truth for protocol constants.
 *
 * Wire format:
 *   Header:  [type:u8][session:i32][surface:i16][sub:u8][flags:u8][seq:i32][corr_id:i16]
 *   Payload: [bytes...]
 *   Strings: [uint16 len] [char[] data]
 *   Integers: little-endian
 *
 * Header is 16 bytes. Signed integers: positive = literal/routable,
 * negative = local-only/directional.
 */

/* --- Header size --- */
#define WIRE_HEADER_SIZE 16

/* --- Flags (wire header byte 7) --- */
#define FLAG_PRIORITY     0x01
#define FLAG_ACK_REQUIRED 0x02
#define FLAG_RECORDED     0x04
#define FLAG_INJECTED     0x08
#define FLAG_COMPRESSED   0x10
#define FLAG_END_OF_BATCH 0x20
#define FLAG_TRACE        0x40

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

/* --- CMD families (wire header byte 0) --- */
#define CMD_SYSTEM    0x01
#define CMD_OK        0x10
#define CMD_FACE      0x20
#define CMD_SURFACE   0x31
#define CMD_VAR       0x32
#define CMD_SIGNAL    0x33
#define CMD_CONFIG    0x34
#define CMD_BLUEPRINT 0x35
#define CMD_CROSSAPP  0x40
#define CMD_ADMIN     0x50
#define CMD_STATE     0x51
#define CMD_PRIVATE_0 0xF8
#define CMD_PRIVATE_1 0xF9
#define CMD_PRIVATE_2 0xFA
#define CMD_PRIVATE_3 0xFB
#define CMD_PRIVATE_4 0xFC
#define CMD_PRIVATE_5 0xFD
#define CMD_PRIVATE_6 0xFE
#define CMD_PRIVATE_7 0xFF

/* --- CMD_SYSTEM sub-commands --- */
#define SUB_HELLO     0
#define SUB_QUIT      1
#define SUB_SHUTDOWN  2

/* --- CMD_OK sub-commands --- */
#define SUB_OK            0x00
#define SUB_ERROR         0x01
#define SUB_OK_HELLO      0x10
#define SUB_OK_SURFACE    0x11
#define SUB_OK_READY      0x12
#define SUB_OK_SHUTDOWN   0x13
#define SUB_OK_QUIT       0x14
#define SUB_OK_BLUEPRINT  0x15
#define SUB_ERROR_DENIED  0x20
#define SUB_ERROR_PARSE   0x21
#define SUB_ERROR_SPAWN   0x22

/* --- CMD_FACE sub-commands --- */
#define SUB_FACE_HELLO    0
#define SUB_FACE_READY    1
#define SUB_FACE_SIGNAL   2
#define SUB_FACE_VAR      3
#define SUB_FACE_LOG      4
#define SUB_FACE_CRASHED  5

/* --- CMD_SURFACE sub-commands --- */
#define SUB_NEW_SURFACE   0
#define SUB_CLOSE         1
#define SUB_CLOSE_ACK     2
#define SUB_LAST_SURFACE  3
#define SUB_SURFACE_GONE  4
#define SUB_REGISTER      5
#define SUB_INIT          6

/* --- CMD_VAR sub-commands --- */
#define SUB_VAR_SET    0
#define SUB_VAR_GET    1
#define SUB_VAR_DELETE 2
#define SUB_VAR_LIST   3

/* --- CMD_SIGNAL sub-commands --- */
#define SUB_SIGNAL_SEND 0
#define SUB_SIGNAL      1

/* --- CMD_CONFIG sub-commands --- */
#define SUB_CONFIG 0

/* --- CMD_BLUEPRINT sub-commands --- */
#define SUB_SEND_BLUEPRINT 0
#define SUB_USE_BLUEPRINT  1

/* --- CMD_CROSSAPP sub-commands --- */
#define SUB_CROSSAPP_CONNECT  0
#define SUB_CROSSAPP_VAR_GET  1
#define SUB_CROSSAPP_VAR_SET  2
#define SUB_CROSSAPP_SIGNAL   3

/* --- CMD_ADMIN sub-commands --- */
#define SUB_ADD_BLUEPRINT      0
#define SUB_REMOVE_BLUEPRINT   1
#define SUB_SAVE_BLUEPRINT     2
#define SUB_ADD_FACADE         3
#define SUB_REMOVE_FACADE      4
#define SUB_SET_DEFAULT_FACADE 5
#define SUB_SET_PREF           6
#define SUB_REGISTER_LOGIC     7
#define SUB_REMOVE_LOGIC       8
#define SUB_ADD_TRANSLATION    9
#define SUB_SET_LANGUAGE       0x0A
#define SUB_CLEAR_CACHE        0x0B
#define SUB_IMPORT_I18N        0x0C
#define SUB_SET_FONT           0x0D
#define SUB_SWITCH_FACADE      0x0E
#define SUB_RELOAD_BLUEPRINT   0x0F
#define SUB_ADMIN_CLOSE_SURFACE 0x10
#define SUB_DECLARE_EXPOSED    0x11
#define SUB_DECLARE_ACCEPTED   0x12

/* --- CMD_STATE sub-commands --- */
#define SUB_STATE_ACK           0
#define SUB_STATE_BLUEPRINTS    1
#define SUB_STATE_FACADES       2
#define SUB_STATE_LOGICS        3
#define SUB_STATE_PREFS         4
#define SUB_STATE_REFRESH       5
#define SUB_STATE_LANGUAGES     6
#define SUB_STATE_TRANSLATIONS  7
#define SUB_STATE_FONTS         8
#define SUB_STATE_SESSIONS      9
#define SUB_STATE_VARS          0x0A

/* --- Stylesheet dialects --- */
#define STYLE_DIALECT_NONE      0
#define STYLE_DIALECT_MASQUE_KV 1
#define STYLE_DIALECT_CSS       2
#define STYLE_DIALECT_QSS       3
#define STYLE_DIALECT_COUNT     4

/* --- Hello flags (in HELLO payload) --- */
#define HELLO_FLAG_ADMIN  0x01

#endif /* MASQUE_WIRE_H */
