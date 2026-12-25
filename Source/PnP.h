#pragma once

#include <stdint.h>

#include "../../Kernel/Source/Include/Kernel/pnp.h"

int32_t pnp_subscribe(void);
int32_t pnp_unsubscribe(void);
int32_t pnp_drain(void);
