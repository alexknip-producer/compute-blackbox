// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>

#define FM1_ICFG(n) (*(volatile uint32_t *)(0x1EEF100u + 4u * ((n) >> 3)))

static inline uint32_t fm1_icfg(void)
{
    uint32_t value;
    __asm__ volatile(" %0 = icfg" : "=r"(value));
    return value;
}

static inline void fm1_irq_off(void) { __asm__ volatile("cli" ::: "memory"); }
static inline void fm1_irq_on(void) { __asm__ volatile("csync\n\tsti" ::: "memory"); }

// Leave each line masked until the application has configured the radio.
static void fm1_irq_attach(uint32_t irq, void (*entry)(void), uint32_t priority)
{
    volatile uint32_t *vectors=(volatile uint32_t *)0x01C7FE00u;
    unsigned shift=4*(irq&7);
    vectors[irq]=(uint32_t)(uintptr_t)entry;
    FM1_ICFG(irq)=(FM1_ICFG(irq)&~(15u<<shift))|(priority<<(shift+1));
}
