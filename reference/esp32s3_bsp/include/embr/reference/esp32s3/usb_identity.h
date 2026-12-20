/**
 * @file usb_identity.h
 * @ingroup embr_reference_esp32s3_board
 * @brief The ESP32-S3 reference bootloader's USB identity.
 */
#pragma once

/** @name USB identity
 *  @{
 *
 */
#define EMBR_REF_USB_MANUFACTURER_STR  "Embr"
#define EMBR_REF_USB_PRODUCT_STR       "Embr Boot ESP32-S3 Reference"
#define EMBR_REF_USB_SERIAL_PREFIX_STR "EMB-"
#define EMBR_REF_USB_BCD_DEVICE        0xB100U
#define EMBR_REF_USB_VID               0x303AU
#define EMBR_REF_USB_PID               0x4002U
/** @} */
