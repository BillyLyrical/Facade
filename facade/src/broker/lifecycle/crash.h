#ifndef FACADE_LIFECYCLE_CRASH_H
#define FACADE_LIFECYCLE_CRASH_H

/*
 * Crash recovery (Phase 6).
 *
 * Face crash: each RUNNING surface on the dead face takes
 *   REPLACE with replace_reason=REASON_FACE_RESTARTED
 * and respawns via lifecycle/replace.c. Finish sends
 *   OK_SURFACE(..., REASON_FACE_RESTARTED)
 * so bind reconnects and replays its var cache.
 *
 * App crash: lifecycle_session_teardown(..., TEARDOWN_APP_DISCONNECT)
 * already maps to REASON_APP_CRASHED on the face destroy path.
 */

#include "../facaded.h"

/* Face process died. `crash_face_type` is the type to respawn (may be NULL).
 * Face table entry for crash_face_idx must already be cleared. */
void lifecycle_face_crash_recover(facaded_t *m, uint32_t crash_face_idx,
                                  const char *crash_face_type);

#endif
