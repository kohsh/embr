/**
 * @file status.h
 * @brief How a HAL call that can fail in more than one way ends.
 *
 * @addtogroup embr_hal
 * @{
 */
#pragma once

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief The result of a HAL call. #EMBR_HAL_OK is 0. @since hal 3.0.0 */
typedef enum embrHalStatus
{
    EMBR_HAL_OK = 0,
    /** The call itself is wrong: a null pointer, a range, an alignment. */
    EMBR_HAL_INVALID,
    /** Something is still running, or another task has the object. */
    EMBR_HAL_BUSY,
    /** It took longer than it may. */
    EMBR_HAL_TIMEOUT,
    /** The hardware reported an error. */
    EMBR_HAL_ERROR,
    /** This chip can't. */
    EMBR_HAL_UNSUPPORTED,
    /** The device didn't answer: an I2C address or byte not acknowledged. */
    EMBR_HAL_NACK,
    /** It was stopped before it was done. */
    EMBR_HAL_CANCELLED,
} embrHalStatus_t;

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
