#include <acl/acl_rt.h>
#include <driver/ascend_hal.h>

extern "C" drvError_t halSqCqAllocate(uint32_t, halSqCqInputInfo *, halSqCqOutputInfo * output) {
    output->sqId = 17;
    return DRV_ERROR_NONE;
}

extern "C" drvError_t halSqTaskSend(uint32_t, halTaskSendInfo *) { return DRV_ERROR_NONE; }

extern "C" aclError aclrtGetDevice(int32_t * deviceId) {
    if (deviceId) *deviceId = 0;
    return ACL_SUCCESS;
}

extern "C" aclError aclrtStreamGetId(aclrtStream, int32_t * streamId) {
    if (streamId) *streamId = 9;
    return ACL_SUCCESS;
}

extern "C" aclError aclrtRecordEvent(aclrtEvent, aclrtStream) { return ACL_SUCCESS; }

extern "C" aclError aclrtDestroyEvent(aclrtEvent) { return ACL_SUCCESS; }

extern "C" aclError aclrtSynchronizeStream(aclrtStream) { return ACL_SUCCESS; }
