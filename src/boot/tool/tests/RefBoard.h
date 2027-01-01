/**
 * @file RefBoard.h
 * @brief The simulated board embr_boot_tool's tests run on: the reference Black Pill.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/sim/SimDevice.h>
#include <embr/reference/blackpill/board.h>

/* ==== Standard Library Includes =========================================== */
#include <cstddef>
#include <cstdint>
#include <vector>

namespace embr::boot::tool::test
{

/** @brief SimDevice options for the reference Black Pill (its layout and board ID). */
inline embr::boot::sim::SimDevice::Options
refBoardOptions()
{
    embr::boot::sim::SimDevice::Options options;
    options.pLayout = embrRefBlackPillBoardLayout();
    options.boardId = EMBR_REF_BOARD_ID;
    return options;
}

/** @brief makeAppBody() for the reference Black Pill's slot. */
inline std::vector<uint8_t>
refAppBody(
    size_t                   size,
    embr::boot::sim::AppKind kind,
    uint8_t                  salt
)
{
    return embr::boot::sim::makeAppBody(
        size, kind, salt, EMBR_REF_APP_LOAD_ADDRESS, EMBR_REF_RAM_START
    );
}

} // namespace embr::boot::tool::test
