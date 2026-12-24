#ifndef FACADE_WIRE_H
#define FACADE_WIRE_H

#include <stdint.h>

/*
 * Wire format types shared across all Facade components.
 * This is the single source of truth for protocol constants.
 *
 * Small header (the only header that exists):
 *   [cmd:u8][session:u16][surface:u8] → 4 bytes
 *
 * cmd is unsigned, always. Two reserved dispatch values select
 * specialized framing (Committee-owned layouts):
 *   0xFF CMD_EXPANDED — sasquatch remote worker/session header
 *   0xFE CMD_RELAY    — dexterity relay/hop header
 * Stock components log and drop on both. Neither is a real command.
 *
 * Command zones (fixed from day one):
 *   0x00–0xDF  Facade commands (flat catalog below)
 *   0xE0–0xFE  Private — unowned; standard components ERROR on these
 *   0xFF       CMD_EXPANDED — sasquatch expanded header (Committee layout)
 *   0xFE       CMD_RELAY    — dexterity expanded header (Committee layout)
 *
 * Payload: [bytes...]
 * Strings: [uint16 len] [char[] data]
 * Integers: little-endian
 *
 * ── Surface identity (Topology A) ──────────────────────────────────
 * surface:u8 is LOCAL TO THE SESSION. It is the app's window index
 * (1..255 per session). There is NO global surface id — do not allocate,
 * log, or route using a process-wide surface number.
 *
 * session:u16 is the facaded session (one app connection).
 *
 * Together they name a window: (session, surface).
 *
 *   app ↔ facaded : connection implies session; surface is that app's
 *                   window index. session in the header may be 0
 *                   (redundant) on the app socket.
 *   face ↔ facaded: BOTH fields are required. A shared face hosts many
 *                   sessions (busy desktop, one face for most apps).
 *                   Face-side maps MUST key on (session, surface), never
 *                   surface alone — two sessions both have surface 1.
 *
 * FACE_READY, NEW_SURFACE, CLOSE, VAR_SET, SIGNAL all name a window with
 * this pair. u8 is enough because it is per-session, not system-wide.
 */

/* --- Header sizes --- */
#define WIRE_HEADER_SMALL    4
#define WIRE_HEADER_SIZE     WIRE_HEADER_SMALL

/*
 * Commands: flat unsigned byte values. Each set occupies a contiguous
 * range for easy bounds checking. Zones: see header comment.
 *
 * Set          First   Last    Count
 * ─────────────────────────────────
 * System       0x00    0x02      3
 * OK           0x10    0x1A     11
 * Face         0x20    0x2E     15
 * Surface      0x30    0x3B     12
 * Var          0x40    0x43      4
 * Admin        0x44    0x58     21
 * Signal       0x59    0x5A      2
 * Config       0x60    0x60      1
 * State        0x61    0x6B     11
 * Blueprint    0x70    0x71      2
 * ─────────────────────────────────
 * Total                     80
 *
 * Unassigned history (do not reuse without cause):
 *   0x03–0x06  were CROSSAPP_*, removed
 *   0x55–0x56  were DECLARE_*, removed
 */

/* System: handshake, lifecycle */
#define CMD_HELLO              0x00
#define CMD_QUIT               0x01
#define CMD_SHUTDOWN           0x02

/* OK: acknowledgements and errors */
#define CMD_OK                 0x10
#define CMD_ERROR              0x11
#define CMD_OK_HELLO           0x12
#define CMD_OK_SURFACE         0x13
#define CMD_OK_READY           0x14
#define CMD_OK_SHUTDOWN        0x15
#define CMD_OK_QUIT            0x16
#define CMD_OK_BLUEPRINT       0x17
#define CMD_ERROR_DENIED       0x18
#define CMD_ERROR_PARSE        0x19
#define CMD_ERROR_SPAWN        0x1A

/* Face: face ↔ facaded */
#define CMD_FACE_HELLO         0x20
#define CMD_FACE_READY         0x21
#define CMD_FACE_SIGNAL        0x22
#define CMD_FACE_VAR           0x23
#define CMD_FACE_LOG           0x24
#define CMD_FACE_CRASHED       0x25
#define CMD_CAPTURE_REQUEST    0x26
#define CMD_CAPTURE_IMAGE      0x27
/* Attach API (option B): face-socket discover / take / release.
 * Same-cmd status replies (STATE_* pattern). Not bind admin. */
#define CMD_FACE_SESSIONS      0x28
#define CMD_FACE_ATTACH        0x29
#define CMD_FACE_RELEASE       0x2A

/* Split-seat write-wheel (composed with OBSERVE): same-cmd status replies.
 * WHEEL_TAKE requires an existing OBSERVE attach on the surface. */
#define CMD_WHEEL_TAKE         0x2B
#define CMD_WHEEL_RELEASE      0x2C

/* Text capture — parallel to CAPTURE_REQUEST/IMAGE. Payload:
 * request: none; reply: [u32 len][u8 utf8...] where len=0 means unsupported.
 * Plain character grid (chrome on, no ANSI). See writing_facades.md. */
#define CMD_CAPTURE_TEXT_REQUEST 0x2D
#define CMD_CAPTURE_TEXT         0x2E

/* CMD_FACE_ATTACH mode (payload u8) */
#define FACE_ATTACH_TAKE       1
#define FACE_ATTACH_GIVEN      2
#define FACE_ATTACH_OBSERVE    3   /* multi-viewer: read-only fan-out, no seat */

/* CMD_FACE_ATTACH / CMD_FACE_RELEASE reply status (payload u8) */
#define FACE_ATTACH_OK         0
#define FACE_ATTACH_DENIED     1
#define FACE_ATTACH_NO_SESSION 2
#define FACE_ATTACH_BUSY       3
#define FACE_ATTACH_UNSUPPORTED 4

/* Surface: surface lifecycle */
#define CMD_NEW_SURFACE        0x30
#define CMD_CLOSE              0x31
#define CMD_CLOSE_ACK          0x32
#define CMD_LAST_SURFACE       0x33   /* deprecated: use CMD_SURFACE_CLOSED */
#define CMD_SURFACE_GONE       0x34
#define CMD_REGISTER           0x35
#define CMD_INIT               0x36
#define CMD_SURFACE_CLOSED     0x37   /* facaded→app: reason, remaining, text */
#define CMD_REOPEN_REQUEST     0x38   /* app→facaded: Because text */
#define CMD_PROMPT_REOPEN      0x39   /* facaded→face: reason, remaining, text */
#define CMD_REOPEN_RESULT      0x3A   /* face→facaded: REOPEN_OK | REOPEN_FORCE_CLOSE */
#define CMD_HIDE_SURFACE       0x3B   /* facaded→face: hide for replace (no user-close) */

/* Var: variable operations */
#define CMD_VAR_SET            0x40
#define CMD_VAR_GET            0x41
#define CMD_VAR_DELETE         0x42
#define CMD_VAR_LIST           0x43

/* Admin: admin commands */
#define CMD_ADD_BLUEPRINT      0x44
#define CMD_REMOVE_BLUEPRINT   0x45
#define CMD_SAVE_BLUEPRINT     0x46
#define CMD_ADD_FACE         0x47
#define CMD_REMOVE_FACE      0x48
#define CMD_SET_DEFAULT_FACE 0x49
#define CMD_SET_PREF           0x4A
#define CMD_REGISTER_LOGIC     0x4B
#define CMD_REMOVE_LOGIC       0x4C
#define CMD_ADD_TRANSLATION    0x4D
#define CMD_SET_LANGUAGE       0x4E
#define CMD_CLEAR_CACHE        0x4F
#define CMD_IMPORT_I18N        0x50
#define CMD_SET_FONT           0x51
#define CMD_SWITCH_FACE      0x52
#define CMD_RELOAD_BLUEPRINT   0x53
#define CMD_ADMIN_CLOSE_SURFACE 0x54
/* 0x55-0x56: unassigned (were cross-app DECLARE_*, removed) */
#define CMD_SET_STYLE          0x57
#define CMD_SET_I18N           0x58   /* Layer 4: personal i18n override (level 3) */

/* Signal: signal operations */
#define CMD_SIGNAL_SEND        0x59
#define CMD_SIGNAL             0x5A

/* Network policy (broker_config net.* — never secrets) */
#define CMD_SET_NETWORK        0x5B   /* [key:u16str][value:u16str]; empty value = delete */

/* Log policy (log_policy table — logging.md §Level / §squiz). Admin sets,
 * facaded pushes to apps. Targets: empty='global', 'app:<identity>',
 * 'face:<face_type>'. 0xFF level on SET = delete the override row. */
#define CMD_SET_LOG            0x5C   /* admin→facaded: [target:u16str][u8 level][u8 rollover][u16 retention] */
#define CMD_LOG_LEVEL          0x5D   /* facaded→app: [u8 level][u8 rollover][u16 retention] */

/* Config: configuration */
#define CMD_CONFIG             0x60

/* State: state responses */
#define CMD_STATE_ACK          0x61
#define CMD_STATE_BLUEPRINTS   0x62
#define CMD_STATE_FACES      0x63
#define CMD_STATE_LOGICS       0x64
#define CMD_STATE_PREFS        0x65
#define CMD_STATE_REFRESH      0x66
#define CMD_STATE_LANGUAGES    0x67
#define CMD_STATE_TRANSLATIONS 0x68
#define CMD_STATE_FONTS        0x69
#define CMD_STATE_SESSIONS     0x6A
#define CMD_STATE_VARS         0x6B

/* Gated-mirror observer var fan-out (mux.md A1–A6).
 * Broker→bind: who is watching a surface; bind starts/stops mirroring.
 * Bind→broker: snapshot burst header; the next n CMD_FACE_VAR on this
 * bind socket are late-join state for ONE observer (not a live fan-out). */
#define CMD_BIND_OBSERVERS     0x6C   /* facaded→app: [u8 count][u8 replay][u16 dest_handle] */
#define CMD_BIND_SNAPSHOT      0x6D   /* app→facaded: [u16 dest_handle][u16 n] + n×FACE_VAR */
#define CMD_STATE_NETWORK      0x6E   /* [count][{key}{value}{hot:u8}{source:u8}]… source: 0 unset, 1 DB, 2 file */
#define CMD_STATE_LOG          0x6F   /* [count][{target}{level:u8}{roll:u8}{keep:u16}]+ */

/* Blueprint: blueprint text delivery */
#define CMD_SEND_BLUEPRINT     0x70
#define CMD_USE_BLUEPRINT      0x71

/* CMD_COUNT: jump table size (must cover all commands) */
#define CMD_COUNT              0x73

/* Specialized framing dispatch values — not real commands.
 * Each selects a Committee-owned expanded header layout.
 * Stock components: log "expanded/relay frame" and drop. */
#define CMD_EXPANDED           0xFF   /* sasquatch remote framing */
#define CMD_RELAY              0xFE   /* dexterity relay framing */

/* --- Stylesheet dialects --- */
#define STYLE_DIALECT_NONE      0
#define STYLE_DIALECT_FACADE_KV 1
#define STYLE_DIALECT_CSS       2
#define STYLE_DIALECT_QSS       3
#define STYLE_DIALECT_COUNT     4

/* --- Hello flags (in HELLO payload) --- */
#define HELLO_FLAG_ADMIN  0x01

/*
 * Reason codes (uint8) on close / replace / recovery messages.
 * V4 lifecycle §2. ADMIN_CLOSE and APP_CLOSE are Facade extensions.
 *
 * Wire payloads:
 *   CMD_CLOSE          face→facaded : u8 reason
 *                      facaded→face : (optional u8 reason; ignored if absent)
 *   CMD_SURFACE_CLOSED facaded→app  : u8 reason, u8 remaining_count,
 *                                     u16 text_len, char text[]
 *   CMD_OK_SURFACE     facaded→app  : [u16 uri_len][uri], u8 reason
 */
#define REASON_NONE                0
#define REASON_USER_CLOSED         1
#define REASON_USER_FORCE_CLOSED   2
#define REASON_APP_QUIT            3
#define REASON_APP_CRASHED         4
#define REASON_HOT_RELOAD          5
#define REASON_FACE_SWAP           6
#define REASON_FACE_RESTARTED      7
#define REASON_TIMEOUT             8
#define REASON_ADMIN_CLOSE         9
#define REASON_APP_CLOSE           10

/* CMD_REOPEN_RESULT payload (u8) */
#define REOPEN_OK            0
#define REOPEN_FORCE_CLOSE   1

static inline const char *reason_name(uint8_t reason)
{
	switch (reason) {
	case REASON_NONE:              return "NONE";
	case REASON_USER_CLOSED:       return "USER_CLOSED";
	case REASON_USER_FORCE_CLOSED: return "USER_FORCE_CLOSED";
	case REASON_APP_QUIT:          return "APP_QUIT";
	case REASON_APP_CRASHED:       return "APP_CRASHED";
	case REASON_HOT_RELOAD:        return "HOT_RELOAD";
	case REASON_FACE_SWAP:         return "FACE_SWAP";
	case REASON_FACE_RESTARTED:    return "FACE_RESTARTED";
	case REASON_TIMEOUT:           return "TIMEOUT";
	case REASON_ADMIN_CLOSE:       return "ADMIN_CLOSE";
	case REASON_APP_CLOSE:         return "APP_CLOSE";
	}
	return "UNKNOWN";
}

#endif /* FACADE_WIRE_H */
