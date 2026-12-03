#include <driver/ascend_hal.h>

extern "C" drvError_t halSqCqAllocate(uint32_t, halSqCqInputInfo *, halSqCqOutputInfo * output) {
    output->sqId = 17;
    return DRV_ERROR_NONE;
}

extern "C" drvError_t halSqTaskSend(uint32_t, halTaskSendInfo *) {
    return DRV_ERROR_NONE;
}
