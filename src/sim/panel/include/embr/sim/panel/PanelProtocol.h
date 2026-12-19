/**
 * @file PanelProtocol.h
 * @brief Wire framing, command encoders, and chunk-resilient RGB565 frame
 * parser for the Renode @c EmbrPanelBridge TCP bridge.
 * @ingroup embr_sim_panel
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace embr::sim
{

/**
 * @defgroup embr_sim_panel Panel Simulator Engine (C++20)
 * @brief The host side of a board's front panel in Renode: the TCP bridge to
 * `EmbrPanelBridge.cs` (frames in, knob turns and presses out), rotary knob
 * widgets (`KnobController`), panel layout (`PanelLayout`), scripted CLI
 * options (`PanelCli`), and the emulated computer's command port
 * (`EmbrUsbOtgFs.cs`). Embr Boot's @ref embr_boot_bench updates the board from
 * the same simulator.
 *
 * No window: a product draws its own panel (SDL2 or anything else) on
 * these, and its unit tests drive them headless.
 * @{
 */

/// Size in bytes of the `VF` frame header sent by `EmbrPanelBridge.cs`.
/// @since sim_panel 1.0.0
inline constexpr size_t kFrameHeaderSize = 8U;

/// Size in bytes of a @p width x @p height RGB565 frame's pixels.
/// @since sim_panel 1.0.0
[[nodiscard]] constexpr size_t
framePayloadSize(
    uint16_t width,
    uint16_t height
)
{
    return static_cast<size_t>(width) * static_cast<size_t>(height) *
           sizeof(uint16_t);
}

/// Size in bytes of one host-to-Renode input command packet.
/// @since sim_panel 1.0.0
inline constexpr size_t kCommandPacketSize = 4U;

/**
 * @brief A knob turn or press for the board, as `EmbrPanelBridge.cs` takes it.
 * @since sim_panel 1.0.0
 */
struct PanelCommand
{
    /**
     * @brief Command discriminant matching `EmbrPanelBridge.cs` wire tags
     * (`'E'` / `'B'`).
     */
    enum class Kind : uint8_t
    {
        Encoder, ///< Relative detents (`value` = signed detents).
        Button,  ///< The knob's switch (`value` = `1` pressed, `0` released).
    };

    Kind    kind  = Kind::Encoder; ///< Target peripheral type.
    uint8_t id    = 0U;            ///< Encoder 1-4 in the bridge's order.
    int8_t  value = 0; ///< Signed detents (Encoder) or `1`/`0` (Button).

    bool operator==(const PanelCommand &other) const = default;
};

/**
 * @brief Parsed metadata header from a Renode `EmbrPanelBridge` frame packet.
 * @since sim_panel 1.0.0
 */
struct FrameHeader
{
    bool     bLedOn       = false; ///< The status LED (`true` = lit).
    uint8_t  backlightPct = 100U;  ///< Backlight brightness `[0..100]`.
    uint16_t width        = 0U;    ///< Frame width in pixels.
    uint16_t height       = 0U;    ///< Frame height in pixels.
};

/**
 * @brief Complete decoded front-panel snapshot pushed by Renode.
 * @since sim_panel 1.0.0
 */
struct PanelFrame
{
    FrameHeader header{}; ///< Decoded LED, backlight, and dimension metadata.
    std::vector<uint16_t>
        pixels; ///< Row-major RGB565 framebuffer (`width * height` pixels).
};

/**
 * @brief Encode a 4-byte rotary-encoder detent injection command (`'E'`, id,
 * detents, 0).
 *
 * @param encId   Encoder channel (`1`-`4`, in the bridge's order).
 * @param detents Signed mechanical detents (`>0` clockwise, `<0`
 *                counter-clockwise).
 * @return Fixed 4-byte wire packet for `EmbrPanelBridge.cs`.
 * @since sim_panel 1.0.0
 */
std::array<uint8_t, kCommandPacketSize>
encodeEncoderCmd(uint8_t encId, int8_t detents);

/**
 * @brief Encode a 4-byte pushbutton state injection command (`'B'`, id,
 * pressed, 0).
 *
 * @param btnId    Button channel (the encoder whose switch it is, `1`-`4`).
 * @param bPressed `true` to press the switch, `false` to release it.
 * @return Fixed 4-byte wire packet for `EmbrPanelBridge.cs`.
 * @since sim_panel 1.0.0
 */
std::array<uint8_t, kCommandPacketSize>
encodeButtonCmd(uint8_t btnId, bool bPressed);

/**
 * @brief Validate and parse an 8-byte `EmbrPanelBridge` frame header.
 *
 * Verifies the `'V'`, `'F'` magic bytes and that the advertised dimensions
 * are exactly @p expectedWidth x @p expectedHeight. Backlight percentages
 * above 100 are clamped to 100.
 *
 * @param pHdr           Pointer to header bytes.
 * @param len            Available bytes (must be at least
 *                       @ref kFrameHeaderSize).
 * @param expectedWidth  Panel width the caller renders.
 * @param expectedHeight Panel height the caller renders.
 * @return Decoded @ref FrameHeader on success, or `std::nullopt` on invalid
 * magic/dimensions.
 * @since sim_panel 1.0.0
 */
std::optional<FrameHeader> parseFrameHeader(
    const uint8_t *pHdr,
    size_t         len,
    uint16_t       expectedWidth,
    uint16_t       expectedHeight
);

/**
 * @brief Compute the alpha opacity `[0..255]` of a black overlay simulating PWM
 * backlight dimming.
 *
 * @param backlightPct Brightness percentage `[0..100]` (values `>100` are
 *                     treated as `100`).
 * @return `0` at 100% brightness (no dimming) up to `255` at 0% brightness
 * (blackout/sleep).
 * @since sim_panel 1.0.0
 */
uint8_t backlightOverlayAlpha(uint8_t backlightPct);

/**
 * @brief Chunk-resilient streaming parser for `EmbrPanelBridge` TCP frame
 * packets.
 *
 * Accepts arbitrary chunk sizes (including 1-byte reads or coalesced
 * multi-frame bursts) and resynchronizes automatically if stray bytes or
 * invalid headers appear on the stream. Frames whose header advertises a size
 * other than the one the parser was built for are dropped as invalid.
 * @since sim_panel 1.0.0
 */
class FrameStreamParser
{
  public:
    /// Build a parser for @p width x @p height frames.
    FrameStreamParser(uint16_t width, uint16_t height);

    /// Frame width this parser accepts.
    [[nodiscard]] uint16_t width() const
    {
        return m_width;
    }

    /// Frame height this parser accepts.
    [[nodiscard]] uint16_t height() const
    {
        return m_height;
    }

    /// Clear buffered partial state while preserving cumulative diagnostic
    /// counters.
    void reset();

    /**
     * @brief Feed incoming TCP stream bytes and invoke @p onFrame for each
     * complete frame.
     *
     * @param pData   Pointer to incoming bytes.
     * @param len     Number of bytes in @p pData.
     * @param onFrame Callback invoked synchronously for every decoded @ref
     *                PanelFrame.
     * @return Number of complete frames emitted during this call.
     */
    size_t feed(
        const uint8_t                                 *pData,
        size_t                                         len,
        const std::function<void(const PanelFrame &)> &onFrame
    );

    /// Total complete frames decoded across the lifetime of this parser.
    [[nodiscard]] size_t framesDecoded() const
    {
        return m_framesDecoded;
    }

    /// Total stray bytes discarded while searching for a valid `'V','F'`
    /// header.
    [[nodiscard]] size_t resyncDrops() const
    {
        return m_resyncDrops;
    }

  private:
    enum class State : uint8_t
    {
        SyncMagic0,
        SyncMagic1,
        ReadHeaderRest,
        ReadPayload,
    };

    void rescanHeaderBytes(const uint8_t *pBytes, size_t len);

    uint16_t             m_width;
    uint16_t             m_height;
    size_t               m_pixelCount;
    State                m_state = State::SyncMagic0;
    uint8_t              m_hdrBuf[kFrameHeaderSize]{};
    size_t               m_hdrPos     = 0U;
    size_t               m_payloadPos = 0U;
    FrameHeader          m_curHeader{};
    std::vector<uint8_t> m_payloadBuf;
    PanelFrame           m_scratchFrame;
    size_t               m_framesDecoded = 0U;
    size_t               m_resyncDrops   = 0U;
};

/** @} */

} // namespace embr::sim
