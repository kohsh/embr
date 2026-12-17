/**
 * @file PanelCli.h
 * @brief Command-line options, scripted timed steps and word-wrapping for
 *        front-panel simulators.
 * @ingroup embr_sim_panel
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace embr::sim
{

/**
 * @addtogroup embr_sim_panel
 * @{
 */

/**
 * @brief One scheduled action in a scripted front-panel run (`--press`,
 *        `--snapshot`, `--caption`, `--quit-after`).
 * @since sim_panel 1.1.0
 */
struct TimedStep
{
    /** @brief What the step does when @ref atMs is reached. */
    enum class Kind : uint8_t
    {
        Press,    /**< Trigger a named action or panel button. */
        Snapshot, /**< Save a window snapshot to @ref value. */
        Caption,  /**< Show (or clear, when empty) narration text @ref value. */
        Quit,     /**< Exit the simulator cleanly. */
    };

    uint32_t    atMs = 0U;          /**< Elapsed milliseconds after start. */
    Kind        kind = Kind::Press; /**< Step type. */
    std::string value;              /**< Action name, file path or caption. */

    bool operator==(const TimedStep &) const = default;
};

/**
 * @brief Parsed command-line options for a front-panel simulator.
 * @since sim_panel 1.1.0
 */
struct PanelSimOptions
{
    std::string host        = "127.0.0.1"; /**< Renode host. */
    uint16_t    port        = 9100U;       /**< Panel bridge port. */
    uint16_t    usbPort     = 0U;          /**< USB command port (0: off). */
    uint16_t    usbDataPort = 0U;      /**< USB data port (0: usbPort - 1). */
    std::filesystem::path  packageDir; /**< Firmware package folder. */
    std::vector<TimedStep> steps;      /**< Scheduled steps. */
};

/**
 * @brief Parses a decimal TCP port (`0..65535`); returns @p fallback if
 *        @p arg is empty or not a valid port number.
 * @since sim_panel 1.1.0
 */
[[nodiscard]] uint16_t parsePortArg(std::string_view arg, uint16_t fallback);

/**
 * @brief Splits `WHAT@MS` at the last `@` into @p what and @p atMs.
 * @param arg            Input string of the form `WHAT@MS`.
 * @param what           Receives the text before `@`.
 * @param atMs           Receives the millisecond offset after `@`.
 * @param bAllowEmpty    Allow an empty `WHAT` (e.g. `@5000` to clear a caption).
 * @return True if @p arg matched.
 * @since sim_panel 1.1.0
 */
[[nodiscard]] bool parseTimedArg(
    std::string_view arg,
    std::string     &what,
    uint32_t        &atMs,
    bool             bAllowEmpty = false
);

/**
 * @brief Parses standard front-panel simulator CLI flags (`--host`, `--port`,
 *        `--usb-port`, `--usb-data-port`, `--packages`, `--press`,
 *        `--snapshot`, `--caption`, `--quit-after`).
 *
 * Unknown arguments are skipped so a product can handle extra flags beside
 * these. When `--usb-port` is non-zero and `--usb-data-port` is omitted,
 * `usbDataPort` defaults to `usbPort - 1`.
 *
 * @param argc   Argument count.
 * @param ppArgv Argument vector.
 * @param out    Populated options (starts from its current defaults).
 * @param error  Set to a human-readable message if parsing fails.
 * @return False on a malformed timed argument.
 * @since sim_panel 1.1.0
 */
[[nodiscard]] bool parsePanelSimOptions(
    int                argc,
    const char *const *ppArgv,
    PanelSimOptions   &out,
    std::string       &error
);

/**
 * @brief Removes and returns every step in @p steps whose `atMs <= elapsedMs`,
 *        preserving their order.
 * @since sim_panel 1.1.0
 */
[[nodiscard]] std::vector<TimedStep>
takeDueSteps(std::vector<TimedStep> &steps, uint32_t elapsedMs);

/**
 * @brief Word-wraps @p text to lines of at most @p maxCharsPerLine characters.
 * @param text            Input text.
 * @param maxCharsPerLine Maximum characters per line (clamped to >= 1).
 * @param maxLines        Maximum lines to keep (`0` keeps all lines).
 * @since sim_panel 1.1.0
 */
[[nodiscard]] std::vector<std::string> wrapPanelText(
    std::string_view text,
    size_t           maxCharsPerLine,
    size_t           maxLines = 0U
);

/** @} */

} // namespace embr::sim
