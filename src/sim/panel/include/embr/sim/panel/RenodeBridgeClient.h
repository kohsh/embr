/**
 * @file RenodeBridgeClient.h
 * @brief Thread-safe TCP bridge client connecting the virtual front panel to
 * Renode's `EmbrPanelBridge.cs`.
 * @ingroup embr_sim_panel
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/sim/panel/PanelProtocol.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace embr::sim
{

/**
 * @addtogroup embr_sim_panel
 * @{
 */

/**
 * @brief Thread-safe snapshot of the latest emulated hardware telemetry and LCD
 * pixels.
 * @since sim_panel 1.0.0
 */
struct PanelSnapshot
{
    bool bConnected =
        false; ///< `true` when TCP link to `EmbrPanelBridge.cs` is live.
    bool     bLedOn       = false;     ///< Latest status LED state.
    uint8_t  backlightPct = 100U;      ///< Latest backlight level `[0..100]`.
    uint64_t frameCount   = 0U;        ///< Cumulative RGB565 frames received.
    std::vector<uint16_t> framebuffer; ///< Latest RGB565 pixels, row by row.
};

/**
 * @brief Background auto-reconnecting TCP client for `EmbrPanelBridge.cs`.
 *
 * Continuously reads `VF` RGB565 frames via @ref FrameStreamParser on a
 * dedicated receiver thread while allowing the UI (or unit test) thread to send
 * 4-byte encoder and button commands safely.
 * @since sim_panel 1.0.0
 */
class RenodeBridgeClient
{
  public:
    /**
     * @brief Construct a bridge client targeting @p host : @p port.
     *
     * @param host IPv4 address of the Renode front-panel server (typically
     *             `"127.0.0.1"`).
     * @param port TCP port exposed by `EmbrPanelBridge.cs` (default `9100`).
     * @param width  The panel's width in pixels (`width:` in the `.repl`).
     * @param height The panel's height in pixels.
     */
    RenodeBridgeClient(
        std::string host,
        uint16_t    port,
        uint16_t    width,
        uint16_t    height
    );

    /// Stops the background worker thread and closes any open socket.
    ~RenodeBridgeClient();

    RenodeBridgeClient(const RenodeBridgeClient &)            = delete;
    RenodeBridgeClient &operator=(const RenodeBridgeClient &) = delete;

    /// Start the background auto-reconnecting receiver thread (idempotent).
    void start();

    /// Signal the receiver thread to terminate cleanly and join it
    /// (idempotent).
    void stop();

    /**
     * @brief Send a rotary-encoder detent command over the active TCP
     * connection.
     *
     * @param encId   Encoder channel (`1` or `2`).
     * @param detents Signed mechanical detents (`0` is a no-op returning
     *                `false`).
     * @return `true` if the 4-byte command was written to the socket.
     */
    bool sendEncoder(uint8_t encId, int8_t detents);

    /**
     * @brief Send a pushbutton state command over the active TCP connection.
     *
     * @param btnId    Button channel (`1` or `2`).
     * @param bPressed `true` for pressed, `false` for released.
     * @return `true` if the 4-byte command was written to the socket.
     */
    bool sendButton(uint8_t btnId, bool bPressed);

    /**
     * @brief Dispatch an abstract @ref PanelCommand over the active TCP
     * connection.
     *
     * @param cmd An encoder or button command.
     * @return `true` if the command was written to the socket.
     */
    bool sendCommand(const PanelCommand &cmd);

    /**
     * @brief Dispatches every command in @p cmds in order.
     * @since sim_panel 1.1.0
     */
    void sendCommands(std::span<const PanelCommand> cmds);

    /**
     * @brief Copy latest telemetry and (if dirty) framebuffer pixels into @p
     * out.
     *
     * @param[out] out Destination snapshot updated with latest state.
     * @return `true` if a new framebuffer arrived since the previous
     * `consumeFrame()` call.
     */
    bool consumeFrame(PanelSnapshot &out);

    /// Copy the current telemetry and full framebuffer snapshot without
    /// clearing the dirty flag.
    [[nodiscard]] PanelSnapshot snapshot() const;

    /// Return `true` when currently connected to `EmbrPanelBridge.cs`.
    [[nodiscard]] bool isConnected() const;

    /// Return cumulative count of decoded RGB565 frames received on this client.
    [[nodiscard]] uint64_t frameCount() const;

  private:
    bool sendRaw(const std::array<uint8_t, kCommandPacketSize> &cmd);
    void rxLoop();
    void sleepInterruptibleMs(int totalMs) const;

    std::string       m_host;
    uint16_t          m_port   = 0U;
    uint16_t          m_width  = 0U;
    uint16_t          m_height = 0U;
    std::atomic<bool> m_bRunning{false};
    std::thread       m_rxThread;

    mutable std::mutex m_txMutex;
    /** Platform socket widened to `intptr_t` (-1 when disconnected). */
    std::intptr_t m_sock;

    mutable std::mutex m_stateMutex;
    PanelSnapshot      m_state;
    bool               m_bFbDirty = false;
};

/** @} */

} // namespace embr::sim
