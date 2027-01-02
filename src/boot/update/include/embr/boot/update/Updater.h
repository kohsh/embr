/**
 * @file Updater.h
 * @ingroup embr_boot_update
 * @brief The update procedure for a device already in update mode: check,
 *        `BEGIN` (consent, erase), `WRITE` every chunk, `FINISH`, `REBOOT`.
 *
 * Running it again after any interruption resumes or restarts the upload, so
 * it converges (plan invariant I-6). Getting the device into update mode and
 * finding its port are the caller's job.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/update/BootloaderClient.h>
#include <embr/boot/update/Package.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <cstdint>
#include <functional>
#include <string>

namespace embr::boot
{

/** @brief Where the update is. @since boot_update 1.0.0 */
enum class UpdateStage : std::uint8_t
{
    Checking,
    WaitingForConsent,
    Erasing,
    Writing,
    Verifying,
    Rebooting,
    Done,
};

/** @brief A progress event. @since boot_update 1.0.0 */
struct UpdateProgress
{
    UpdateStage stage = UpdateStage::Checking;
    uint32_t    done  = 0;
    uint32_t    total = 0;
};

/** @brief Why an update failed. @since boot_update 1.0.0 */
enum class UpdateError : std::uint8_t
{
    None,
    /** @brief The device stopped answering or went away. */
    Transport,
    /** @brief It isn't a protocol 1 bootloader. */
    NotABootloader,
    WrongBoard,
    TooLarge,
    WrongLoadAddress,
    NeedsNewerBootloader,
    /** @brief The bootloader refused the image's signature. */
    BadSignature,
    /** @brief Nobody pressed the update button for an unsigned image. */
    ConsentDenied,
    /** @brief The bootloader won't write: BOR is not set. */
    UnsafePower,
    /** @brief Erasing failed. */
    EraseFailed,
    /** @brief Writing failed. */
    WriteFailed,
    /** @brief The final check failed after a fresh upload. */
    VerifyFailed,
    /** @brief The device answered something unexpected. */
    Protocol,
};

/** @brief How an update ended. @since boot_update 1.0.0 */
struct UpdateResult
{
    UpdateError error = UpdateError::None;
    /** @brief The device's status code behind the error, if any. */
    embrBootStatus_t deviceStatus = EMBR_BOOT_OK;
    /** @brief The upload resumed instead of starting afresh. */
    bool bResumed = false;
    /** @brief The image was unsigned (or by an unknown key) and the user consented. */
    bool bConsented = false;
    /** @brief A description for people. */
    std::string message;

    [[nodiscard]] bool ok() const
    {
        return error == UpdateError::None;
    }
};

/** @brief Options. @since boot_update 1.0.0 */
struct UpdaterOptions
{
    /** @brief Erase even if the upload could resume. */
    bool bForceErase = false;
    /**
     * @brief Skip the computer's own checks (board, address, size, protocol)
     *        and let the device refuse: for testing the device's checks.
     */
    bool bSkipHostChecks = false;
    /** @brief Send `REBOOT` at the end (tests may want to stay). */
    bool bReboot = true;
    /**
     * @brief How long to wait for the consent press. Counted in polls; with
     *        ClientOptions::clock, the device's clock has to have passed it too.
     */
    std::chrono::milliseconds consentTimeout{70000};
    /** @brief How long the erase may take. Counted like @ref consentTimeout. */
    std::chrono::milliseconds eraseTimeout{30000};
    /** @brief Pause between `STATUS` polls; at least 1 ms, whatever this says. */
    std::chrono::milliseconds pollInterval{50};
};

/** @brief Runs updates against one bootloader. @since boot_update 1.0.0 */
class Updater
{
  public:
    using ProgressCallback = std::function<void(const UpdateProgress &)>;

    explicit Updater(BootloaderClient &client, UpdaterOptions options = {});

    /** @brief Updates the device to @p package. Never throws for device or transport errors. */
    UpdateResult
    run(const Package &package, const ProgressCallback &onProgress = {});

    /** @brief A short name for @p error. */
    static const char *errorName(UpdateError error);

    /** @brief A short name for a device status. */
    static const char *statusName(embrBootStatus_t status);

    /** @brief A short name for a session state (#embrBootState_t). */
    static const char *stateName(uint8_t state);

    /** @brief A short name for why the device is in update mode (#embrBootEntryReason_t). */
    static const char *reasonName(uint8_t reason);

    /** @brief A short name for the installed app's status (#embrBootAppStatus_t). */
    static const char *appStatusName(uint8_t status);

  private:
    BootloaderClient &m_client;
    UpdaterOptions    m_options;
};

} // namespace embr::boot
