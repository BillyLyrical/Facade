/* log_bridge.c */
/* libipc's log.o is hidden inside libfacade-broker.so and keeps its own
 * facade_log_fp — separate from facaded's log_host.o copy. Session/REGISTER
 * logs were therefore dropped. Open the mechanism copy on the same file. */

#include "../log.h"
#include "broker.h"

FACADE_API void facade_broker_log_open(const char *path)
{
	facade_log_open(path);
}

FACADE_API void facade_broker_log_close(void)
{
	facade_log_close();
}

FACADE_API void facade_broker_log_set_session(unsigned session_id)
{
	facade_log_set_session(session_id);
}
