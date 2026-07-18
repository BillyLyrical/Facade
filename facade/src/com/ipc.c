#include "ipc.h"
#include "../log.h"

#include <stdlib.h>
#include <string.h>

#include <nng/nng.h>

void ipc_event_free(ipc_event_t *evt)
{
	free(evt);
}

const char *ipc_err_str(int err)
{
	if (err >= 0)
		return "success";
	int nng_code = -err;
	if (nng_code >= 0 && nng_code <= 1000)
		return nng_strerror((nng_err) nng_code);
	return strerror(-err);
}
