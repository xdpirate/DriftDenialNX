/* C shims for the two raw hid calls we make. They live in C because libstratosphere's
 * serviceMitmDispatch* macros use C compound literals (same approach as ams_mitm's
 * dns_mitm/sfdnsres_shim.c). */
#pragma once
#include <switch.h>

#ifdef __cplusplus
extern "C" {
#endif

/* hid cmd 0 CreateAppletResource(aruid), forwarded on the mitm'd session with the
 * client's real process id. On success *out_resource is the real IAppletResource. */
Result hidShimCreateAppletResource(Service *forward_service, Service *out_resource, u64 aruid, u64 process_id);

/* IAppletResource cmd 0 GetSharedMemoryHandle. *out_handle is a copy handle we own. */
Result hidShimGetSharedMemoryHandle(Service *resource, Handle *out_handle);

#ifdef __cplusplus
}
#endif
