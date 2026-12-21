/**
 * @file test_key.h
 * @ingroup embr_reference_common
 * @brief The test signing key every reference bootloader trusts (its seed:
 *        src/boot/tests/keys/test_signing_seed.hex). A product trusts its own
 *        keys.
 */
#pragma once

/** @brief The test signing key's ID (key slot 0). */
#define EMBR_REF_TEST_KEY_ID 0U

/** @brief The test signing key's Ed25519 public key, as an initializer. */
#define EMBR_REF_TEST_PUBLIC_KEY                                               \
    {                                                                          \
        0xed, 0x54, 0xa5, 0x9f, 0xb1, 0xac, 0x3a, 0x51, 0x23, 0x93, 0x51,      \
        0x36, 0x29, 0x41, 0xb8, 0x68, 0xe8, 0x5a, 0x60, 0xe3, 0xd7, 0xb2,      \
        0x48, 0x5d, 0x82, 0x88, 0x21, 0xdc, 0x7a, 0x69, 0xc2, 0x79,            \
    }
