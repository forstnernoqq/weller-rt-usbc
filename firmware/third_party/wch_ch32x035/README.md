# WCH CH32X035 support files (vendored)

From <https://github.com/openwch/ch32x035> (EVT package), commit `af1c85f9dada11d71ceaa8866b8874399567e97e 2026-11-02`. Copyright Nanjing Qinheng Microelectronics (WCH);
their notice: "This software (modified or not) and binary are used for microcontroller manufactured by Nanjing Qinheng
Microelectronics." No other license file is published with the EVT package.

| Here | From the EVT package | Changes |
|---|---|---|
| `inc/ch32x035.h`, `inc/ch32x035_*.h`, `src/ch32x035_*.c` | `EVT/EXAM/SRC/Peripheral` (subset: adc, dma, exti, flash, gpio, iwdg, misc, opa, rcc, tim, usart, usbpd) | none |
| `inc/core_riscv.h`, `src/core_riscv.c` | `EVT/EXAM/SRC/Core` | none |
| `inc/system_ch32x035.h`, `src/system_ch32x035.c` | `EVT/EXAM/USBPD/USBPD_SNK/User` (48 MHz HSI) | none |
| `inc/ch32x035_conf.h` | same | reduced to the vendored headers |
| `startup/startup_ch32x035.S` | `EVT/EXAM/SRC/Startup` | INTSYSCR (CSR 0x804) = 0x2 instead of 0x3: nesting on, hardware stacking off, because the handlers are built with a stock GCC and `__attribute__((interrupt))`; mstatus = 0x1888 instead of 0x88: `main` runs in machine mode, because `irq_lock()` uses mstatus.MIE (illegal instruction in user mode) |

Not vendored: the closed `libCH32_USBPD.a` (only used by WCH's CH211 example; the firmware has its own PD sink in
`src/drv/pd_sink.c` on a PHY written after `EVT/EXAM/USBPD/USBPD_SNK/User/PD_Process.c`).
