/**
 * @file dormant.h
 * @brief The DORMANT state: every clock stops, until a pin or the always-on timer.
 */

#pragma once

/* ==== Function Prototypes ================================================= */

/**
 * @brief Runs the chip from the crystal alone, stops that, and has all clocks back as they
 *        were when it returns. With interrupts off. Something has to be set to wake it, or it
 *        never comes back.
 */
void embrHalRp2350Dormant(void);
