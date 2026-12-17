/* WRT v2 firmware — compile-time configuration and board constants.
 * Spec references (§) point to docs/firmware_spec_v1.md; "v2 §" points to docs/board_spin_v2.md (rev 2). */
#ifndef CONFIG_H
#define CONFIG_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define FW_VERSION_STR "0.2.0"
#define HW_VERSION_STR "2.0"

/* ---- build switches (§4.8) ------------------------------------------------ */
#ifndef HEATER_ENABLED
#define HEATER_ENABLED 0          /* 0 during bring-up: the PWM output is never enabled */
#endif
#ifndef HEATER_DUMMY_LOAD
#define HEATER_DUMMY_LOAD 0       /* relax tip/first-run gating for bench tests with a resistor */
#endif
#ifndef DISPLAY_REQUIRED
#define DISPLAY_REQUIRED 1        /* heater off when the display is dead for > 10 s */
#endif
#ifndef DISPLAY_VARIANT
#define DISPLAY_VARIANT 3         /* index into display_variants[] (§3.1a): 3 = 0.49" 64x32 */
#endif
#ifndef PD_MAX_MV
#define PD_MAX_MV 12000           /* ceiling for the PD request (§6.1, v2 §10) */
#endif
#ifndef FRAME_US
#define FRAME_US 50000            /* control frame (§5.4) */
#endif
#ifndef UI_LAYOUT_96X16
#define UI_LAYOUT_96X16 1         /* the 96x16 layout of v1; the firmware build sets 0 (v2 has the 64x32 panel), host tests keep it */
#endif
#ifndef LOG_LEVEL
#define LOG_LEVEL 2               /* 0 ERR, 1 WRN, 2 INF, 3 DBG */
#endif
#ifndef VREFINT_CHECK
#define VREFINT_CHECK 1           /* 0: skip the VDD plausibility check (E06). VREFINT is ADC channel 15, which does not work on CH32X035
                                     lots with a 0 as the 5th digit from the end of the lot number (datasheet §1.4.16) */
#endif
#ifndef HW_CUTOFF
#define HW_CUTOFF 0               /* 1: CMP1 (T_CH1 vs CMP_TH on PC3) drives PA1, and TIM1's break input (pin 16) stops the PWM.
                                     Needs JP2 closed. With R41/R42 = 100k/100k the threshold is 1.65 V = 4.2 mV tip EMF, which is
                                     inside the normal range at high setpoints: change the divider before enabling it (README) */
#endif
#ifndef BOOT_UPDATE_HOLD
#define BOOT_UPDATE_HOLD 1        /* 1: UP and DOWN held at power-up for 2 s enter the USB update mode */
#endif

#if PD_MAX_MV > 15000
#error "PD_MAX_MV above 15 V is not allowed (20 V is locked out, §2.4/§6)"
#endif
#if FRAME_US < 20000 || FRAME_US > 65000
#error "FRAME_US must be within 20000..65000"
#endif

/* ---- control frame timing (§5.4, v2 §3.2) ------------------------------------ */
#define T_BLANK_US   2000         /* heater off -> first ADC sample (two filter poles settle in ~0.4 ms, sense RC 1.3 ms) */
#define T_BURST_US    600         /* ADC burst length (budget; the burst itself takes ~0.1 ms) */
#define T_GUARD_US    500         /* margin before the next frame */
#define FRAME_MS     (FRAME_US / 1000)
#ifndef CARRIER_HZ
#define CARRIER_HZ  10000         /* heater PWM carrier on TIM1_CH1 (v2 §3.2). 20000 (inaudible) ONLY with R15 = 470 ohm: with 1k Q2 turns
                                     off too slowly and overheats */
#endif
#define CARRIER_UPDATE_HZ 10000   /* the ramp is updated at this rate (TIM1 repetition counter), whatever the carrier */
#if CARRIER_HZ != 10000 && CARRIER_HZ != 20000
#error "CARRIER_HZ must be 10000 or 20000"
#endif
#ifndef CARRIER_RAMP_US
#define CARRIER_RAMP_US 2000      /* soft duty ramp after and before the measurement hole (v2 §3.6): less ticking; 0 = hard edges */
#endif
#ifndef CARRIER_SPREAD
#define CARRIER_SPREAD 0          /* 1: random carrier period (9.0 .. 11.2 kHz, mean 10 kHz): the whine becomes a hiss */
#endif
#if CARRIER_SPREAD && CARRIER_HZ != 10000
#error "CARRIER_SPREAD is made for the 10 kHz carrier"
#endif

/* ---- analog chain (v2 §4) ------------------------------------------------------ */
#define ADC_BURST_N       16      /* thermocouple conversions per burst (12-bit each) */
#define ADC_OVS_FULL  65520u      /* the chain works on a 16 x 4095 scale (v1 heritage): raw16 = mean12 * 16 */
#define AMP_R16_OHM   47000
#define AMP_R17_OHM     120
#define AMP_GAIN_MILLI 392667     /* (1 + 47000/120) x 1000 */
#define VDD_NOMINAL_MV  3310      /* TPS62932 with 47k/15k: 0.8 V x (1 + 47/15) = 3.307 V; the ADC reference is VDD */
#define RAW_OVERRANGE  63500u     /* ~97 % of full scale: also the open-input state (R30-R32 bias pull the input up) */
#define RAW_UNDERRANGE   48u
#define VDDA_MIN_MV    3000
#define VDDA_MAX_MV    3600
#define VREFINT_NOM_MV 1200       /* datasheet 1.16 .. 1.24 V, no factory calibration value */

/* VH / OUT sense dividers: 120k over 15k (v2 §6) -> V = adc * VDD * 135 / 15 */
#define SENSE_RTOP_OHM 120000u
#define SENSE_RBOT_OHM  15000u

/* NTC cold junction: 10k B3435 (RT1, low side) with R23 10k to 3V3 (ratiometric) */
#define NTC_R25_OHM     10000u
#define NTC_B           3435u
#define NTC_RREF_OHM    10000u

/* ---- I2C devices (§2.7) -------------------------------------------------------- */
#define I2C_ADDR_OLED_A   0x3C
#define I2C_ADDR_OLED_B   0x3D

/* ---- limits ------------------------------------------------------------------------ */
#define SETPOINT_MIN_C   150
#define SETPOINT_MAX_C   450
#define T_ABS_MAX_C      500      /* hard ceiling for the over-temperature cut (§5.6) */

/* ---- heater supply (v2 §3.3) ------------------------------------------------------- */
#define Q3_SETTLE_MS       60u    /* Q3 ramps the bank in ~7 ms; VH must be in range this long after Q3 was switched on */
#define VH_MIN_PCT         80u    /* VH must be within 80 .. 115 % of the contract voltage */
#define VH_MAX_PCT        115u
#define VH_COLLAPSE_PCT    70u    /* below this while heating: power lost (E05) */
#define OUT_STUCK_PCT      50u    /* OUT above this share of VH in the measurement hole: Q2 shorted (E09) */
#endif
