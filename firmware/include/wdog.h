#ifndef WDOG_H
#define WDOG_H

#include <stdbool.h>
#include <stdint.h>

bool wdog_caused_reboot(void);

void wdog_start(uint32_t timeout_ms);

void wdog_feed(void);

#endif
