/**
 * @file usb_identity.h
 * @ingroup embr_reference_pico2_board
 * @brief The USB identity of the Pico 2 reference board's bootloader.
 */
#pragma once

/** @brief USB manufacturer string. */
#define EMBR_REF_USB_MANUFACTURER_STR "Embr"
#if defined(EMBR_REF_BOARD_RP2350_PICO2_RISCV)
/** @brief USB product string (RISC-V). */
#define EMBR_REF_USB_PRODUCT_STR "Embr Boot RP2350 RISC-V Reference"
#else
/** @brief USB product string (ARM). */
#define EMBR_REF_USB_PRODUCT_STR "Embr Boot RP2350 ARM Reference"
#endif
/** @brief USB serial prefix, followed by the MCU UID in hex. */
#define EMBR_REF_USB_SERIAL_PREFIX_STR "EMB-"
/** @brief `bcdDevice`: `0xB1` (protocol 1) and the minor version. */
#define EMBR_REF_USB_BCD_DEVICE 0xB100U
/** @brief USB vendor ID. */
#define EMBR_REF_USB_VID 0x2E8AU
/** @brief USB product ID. */
#define EMBR_REF_USB_PID 0x000AU
