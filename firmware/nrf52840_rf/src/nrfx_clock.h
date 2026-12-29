#pragma once
/* Minimal nrfx v2 clock subset needed by TinyUSB 0.19.0 dcd_nrf5x.c.
 * This bare-metal build has no nrfx_config.h, so the few clock register
 * helpers TinyUSB needs are implemented here against the MDK device headers
 * only. */
#include "nrf.h"
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

typedef enum {
    NRF_CLOCK_HFCLK_LOW_ACCURACY = 0,
    NRF_CLOCK_HFCLK_HIGH_ACCURACY = 1
} nrf_clock_hfclk_t;

typedef enum {
    NRF_CLOCK_TASK_HFCLKSTART = offsetof(NRF_CLOCK_Type, TASKS_HFCLKSTART),
    NRF_CLOCK_TASK_HFCLKSTOP = offsetof(NRF_CLOCK_Type, TASKS_HFCLKSTOP)
} nrf_clock_task_t;

typedef enum {
    NRF_CLOCK_EVENT_HFCLKSTARTED = offsetof(NRF_CLOCK_Type, EVENTS_HFCLKSTARTED)
} nrf_clock_event_t;

static inline bool nrf_clock_hf_is_running(NRF_CLOCK_Type const *p_reg, nrf_clock_hfclk_t clk_src)
{
    return (p_reg->HFCLKSTAT & CLOCK_HFCLKSTAT_STATE_Msk) != 0u &&
           (((p_reg->HFCLKSTAT & CLOCK_HFCLKSTAT_SRC_Msk) >> CLOCK_HFCLKSTAT_SRC_Pos) ==
            (uint32_t)clk_src);
}

static inline void nrf_clock_event_clear(NRF_CLOCK_Type *p_reg, nrf_clock_event_t event)
{
    volatile uint32_t *reg = (volatile uint32_t *)((uintptr_t)p_reg + (uintptr_t)event);
    *reg = 0u;
    (void)*reg; /* read back so the clear has reached the peripheral bus */
}

static inline void nrf_clock_task_trigger(NRF_CLOCK_Type *p_reg, nrf_clock_task_t task)
{
    volatile uint32_t *reg = (volatile uint32_t *)((uintptr_t)p_reg + (uintptr_t)task);
    *reg = 1u;
}
