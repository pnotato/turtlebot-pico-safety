#ifndef REG_H
#define REG_H

#include <stdint.h>

#define REG(base, offset)      (*(volatile uint32_t *)((uintptr_t)(base) + (offset)))
#define REG_XOR(base, offset)  REG((base) + 0x1000u, offset)
#define REG_SET(base, offset)  REG((base) + 0x2000u, offset)
#define REG_CLR(base, offset)  REG((base) + 0x3000u, offset)

#endif
