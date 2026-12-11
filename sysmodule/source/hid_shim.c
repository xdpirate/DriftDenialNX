#include "hid_shim.h"
#include <stratosphere/sf/sf_mitm_dispatch.h>

Result hidShimCreateAppletResource(Service *forward_service, Service *out_resource, u64 aruid, u64 process_id) {
    return serviceMitmDispatchIn(forward_service, 0, aruid,
        .in_send_pid = true,
        .out_num_objects = 1,
        .out_objects = out_resource,
        .override_pid = process_id,
    );
}

Result hidShimGetSharedMemoryHandle(Service *resource, Handle *out_handle) {
    return serviceDispatch(resource, 0,
        .out_handle_attrs = { SfOutHandleAttr_HipcCopy },
        .out_handles = out_handle,
    );
}
