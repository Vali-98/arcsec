#include "SessionActivity.h"
#include <Carbon/Carbon.h>

// Display-sleep assertions do not reset the screen-saver idle timer. Carbon
// still provides this operation without generating keyboard or pointer events.
int32_t ArcsecResetIdleTimer(void) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    return UpdateSystemActivity(UsrActivity);
#pragma clang diagnostic pop
}
