/**
 * @file f23_boot_app.cpp
 * @brief F-23 fuzzer: `embrBootAppInit()`, `CheckIn`, `Service`, `Confirm`,
 *        and `IsConfirmed` on a bounds-checked fake `embrBootAppPort_t`.
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/app/boot_app.h>
#include <embr/boot/contract/info_block.h>
#include <embr/boot/contract/mailbox.h>
#include <embr/boot/contract/slot_layout.h>
#include <fuzzer/FuzzedDataProvider.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace
{

uint32_t
readLe32
(
    const uint8_t *p
)
{
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8U) |
           (static_cast<uint32_t>(p[2]) << 16U) |
           (static_cast<uint32_t>(p[3]) << 24U);
}

void
writeLe32
(
    uint8_t *p,
    uint32_t v
)
{
    p[0] = static_cast<uint8_t>(v & 0xFFU);
    p[1] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
    p[2] = static_cast<uint8_t>((v >> 16U) & 0xFFU);
    p[3] = static_cast<uint8_t>((v >> 24U) & 0xFFU);
}

class FuzzAppBoard
{
  public:
    FuzzAppBoard()
    {
        m_slot.fill(0xFFU);
        m_state.fill(0xFFU);
        m_info.magic             = EMBR_BOOT_INFO_BLOCK_MAGIC;
        m_info.bootloaderVersion = 0x01020003U;
        m_info.protocolVersion   = 0x00010000U;
        m_info.capabilities      = 0x5U;
        m_info.boardId           = 0x0F411E01U;
        m_info.crc               = embrBootInfoBlockComputeCrc(&m_info);
        embrBootMailboxReset(&m_mailbox);
        m_vectorTable = slotAddress() + EMBR_BOOT_SLOT_OFF_BODY;

        m_port.pfnProgram      = &FuzzAppBoard::program;
        m_port.pfnRead         = &FuzzAppBoard::read;
        m_port.pfnWatchdogKick = &FuzzAppBoard::watchdogKick;
        m_port.pfnReset        = &FuzzAppBoard::reset;
        m_port.pfnVectorTable  = &FuzzAppBoard::vectorTable;
        m_port.pfnOnConfirm    = nullptr;
        m_port.pCtx            = this;
    }

    [[nodiscard]] const uint8_t *slotPtr() const
    {
        const auto raw = reinterpret_cast<uintptr_t>(m_slot.data());
        const auto off =
            static_cast<size_t>(((raw + 255U) & ~uintptr_t{255U}) - raw);
        return m_slot.data() + off;
    }

    [[nodiscard]] uintptr_t slotAddress() const
    {
        return reinterpret_cast<uintptr_t>(slotPtr());
    }

    [[nodiscard]] uintptr_t stateBufferAddress() const
    {
        const auto raw = reinterpret_cast<uintptr_t>(m_state.data());
        return (raw + 255U) & ~uintptr_t{255U};
    }

    [[nodiscard]] uintptr_t confirmedAddress() const
    {
        const uintptr_t base = (m_stateAddress != 0U)
                                   ? m_stateAddress
                                   : (slotAddress() + EMBR_BOOT_SLOT_OFF_STATE);
        const uint16_t  stride =
            (m_stateWordStride != 0U) ? m_stateWordStride : 4U;
        return base +
               embrBootSlotStateOffset(EMBR_BOOT_STATE_IDX_CONFIRMED, stride);
    }

    [[nodiscard]] uint32_t readConfirmedWord() const
    {
        const uint8_t *p = resolveConstPtr(confirmedAddress(), 4U);
        if (p == nullptr)
        {
            std::abort();
        }
        return readLe32(p);
    }

    void writeConfirmedWord(
        uint32_t val
    )
    {
        uint8_t *p = resolvePtr(confirmedAddress(), 4U);
        if (p == nullptr)
        {
            std::abort();
        }
        writeLe32(p, val);
    }

    embrBootAppConfig_t config(
        uint32_t taskCount
    )
    {
        return {
            .pSlot               = slotPtr(),
            .stateAddress        = m_stateAddress,
            .stateWordStride     = m_stateWordStride,
            .programGranuleBytes = m_programGranuleBytes,
            .pInfoBlock          = &m_info,
            .pMailbox            = &m_mailbox,
            .taskCount           = taskCount,
            .pPort               = &m_port,
        };
    }

    void configure(
        uintptr_t stateAddress,
        uint16_t  stride,
        uint16_t  granule,
        bool      bCustomRead,
        bool      bAllowProgram,
        bool      bConfirmHook,
        bool      bConfirmHookResult,
        bool      bFailProgram,
        bool      bFailRead
    )
    {
        m_stateAddress        = stateAddress;
        m_stateWordStride     = stride;
        m_programGranuleBytes = granule;
        m_port.pfnRead        = bCustomRead ? &FuzzAppBoard::read : nullptr;
        m_port.pfnProgram   = bAllowProgram ? &FuzzAppBoard::program : nullptr;
        m_port.pfnOnConfirm = bConfirmHook ? &FuzzAppBoard::onConfirm : nullptr;
        m_bConfirmHookResult = bConfirmHookResult;
        m_bFailProgram       = bFailProgram;
        m_bFailRead          = bFailRead;
    }

    embrBootInfoBlock_t &info()
    {
        return m_info;
    }
    embrBootMailbox_t &mailbox()
    {
        return m_mailbox;
    }
    void setVectorTable(
        uintptr_t addr
    )
    {
        m_vectorTable = addr;
    }

    int  kicks       = 0;
    int  resets      = 0;
    int  programs    = 0;
    bool bOutOfRange = false;

  private:
    [[nodiscard]] const uint8_t *resolveConstPtr(
        uintptr_t address,
        size_t    len
    ) const
    {
        if (m_stateAddress == 0U ||
            m_stateAddress == (slotAddress() + EMBR_BOOT_SLOT_OFF_STATE))
        {
            const uintptr_t stateLo = slotAddress() + EMBR_BOOT_SLOT_OFF_STATE;
            const uintptr_t stateHi = slotAddress() + EMBR_BOOT_SLOT_OFF_BODY;
            if ((address >= stateLo) && ((address + len) <= stateHi))
            {
                return slotPtr() + (address - slotAddress());
            }
            return nullptr;
        }
        const uintptr_t dedLo = stateBufferAddress();
        const uintptr_t dedHi = dedLo + 0x800U;
        if ((address >= dedLo) && ((address + len) <= dedHi))
        {
            return m_state.data() +
                   (dedLo - reinterpret_cast<uintptr_t>(m_state.data())) +
                   (address - dedLo);
        }
        return nullptr;
    }

    uint8_t *resolvePtr(
        uintptr_t address,
        size_t    len
    )
    {
        return const_cast<uint8_t *>(resolveConstPtr(address, len));
    }

    static bool program(
        void          *pCtx,
        uintptr_t      address,
        const uint8_t *pData,
        size_t         len
    )
    {
        auto    &b    = *static_cast<FuzzAppBoard *>(pCtx);
        uint8_t *pDst = b.resolvePtr(address, len);
        if (pDst == nullptr)
        {
            b.bOutOfRange = true;
            std::abort();
        }
        if (b.m_bFailProgram || (pData == nullptr) || (len == 0U))
        {
            return false;
        }
        // bl_hal.h: whole granules, aligned, or the confirmed word's own bytes.
        const uint16_t effGranule = std::min<uint16_t>(
            256U, (b.m_programGranuleBytes != 0U) ? b.m_programGranuleBytes : 4U
        );
        const bool bGranules =
            ((address % effGranule) == 0U) && ((len % effGranule) == 0U);
        const bool bStateWord =
            (address == b.confirmedAddress()) &&
            (len ==
             embrBootSlotStateProgramBytes(effGranule, b.m_stateWordStride));
        if (!bGranules && !bStateWord)
        {
            std::abort();
        }
        ++b.programs;
        for (size_t i = 0U; i < len; ++i)
        {
            pDst[i] &= pData[i];
            if (pDst[i] != pData[i])
            {
                return false;
            }
        }
        return true;
    }

    static bool read(
        void     *pCtx,
        uintptr_t address,
        uint8_t  *pOut,
        size_t    len
    )
    {
        auto          &b    = *static_cast<FuzzAppBoard *>(pCtx);
        const uint8_t *pSrc = b.resolveConstPtr(address, len);
        if (pSrc == nullptr)
        {
            b.bOutOfRange = true;
            std::abort();
        }
        if (b.m_bFailRead || (pOut == nullptr))
        {
            return false;
        }
        std::memcpy(pOut, pSrc, len);
        return true;
    }

    static void watchdogKick(
        void *pCtx
    )
    {
        ++static_cast<FuzzAppBoard *>(pCtx)->kicks;
    }
    static void reset(
        void *pCtx
    )
    {
        ++static_cast<FuzzAppBoard *>(pCtx)->resets;
    }
    static uintptr_t vectorTable(
        void *pCtx
    )
    {
        return static_cast<FuzzAppBoard *>(pCtx)->m_vectorTable;
    }
    static bool onConfirm(
        void *pCtx
    )
    {
        return static_cast<FuzzAppBoard *>(pCtx)->m_bConfirmHookResult;
    }

    std::array<uint8_t, 0x400U + 255U> m_slot{};
    std::array<uint8_t, 0x800U + 255U> m_state{};
    uintptr_t                          m_stateAddress{0U};
    uintptr_t                          m_vectorTable{0U};
    embrBootAppPort_t                  m_port{};
    embrBootInfoBlock_t                m_info{};
    embrBootMailbox_t                  m_mailbox{};
    uint16_t                           m_stateWordStride{0U};
    uint16_t                           m_programGranuleBytes{0U};
    bool                               m_bConfirmHookResult{true};
    bool                               m_bFailProgram{false};
    bool                               m_bFailRead{false};
};

void
stepAppService
(
    const FuzzAppBoard                        &board,
    embrBootApp_t                             &app,
    bool                                       bManaged,
    uint32_t                                   effTasks,
    std::array<bool, EMBR_BOOT_APP_MAX_TASKS> &checkedModel
)
{
    bool bAll = true;
    for (uint32_t t = 0U; t < effTasks; ++t)
    {
        if (!checkedModel[t])
        {
            bAll = false;
            break;
        }
    }
    const int  kicksBefore = board.kicks;
    const bool bFed        = embrBootAppService(&app);
    if (bFed != bAll)
    {
        std::abort();
    }
    if (bFed)
    {
        checkedModel.fill(false);
    }
    const int wantDelta = (bManaged && bAll) ? 1 : 0;
    if (board.kicks != (kicksBefore + wantDelta))
    {
        std::abort();
    }
}

void
stepAppConfirm
(
    FuzzAppBoard  &board,
    embrBootApp_t &app,
    bool           bManaged,
    bool           bFailRead
)
{
    const int  progsBefore = board.programs;
    const bool bOk         = embrBootAppConfirm(&app);
    if (!bManaged)
    {
        if (bOk || (board.programs != progsBefore))
        {
            std::abort();
        }
    }
    else if (bOk &&
             (bFailRead ||
              (board.readConfirmedWord() == EMBR_BOOT_SLOT_WORD_ERASED) ||
              !embrBootAppIsConfirmed(&app) ||
              !embrBootMailboxIsValid(&board.mailbox())))
    {
        std::abort();
    }
}

void
stepAppOp
(
    FuzzedDataProvider                        &fdp,
    FuzzAppBoard                              &board,
    embrBootApp_t                             &app,
    bool                                       bManaged,
    bool                                       bFailRead,
    uint32_t                                   effTasks,
    std::array<bool, EMBR_BOOT_APP_MAX_TASKS> &checkedModel
)
{
    const auto op = fdp.ConsumeIntegralInRange<uint8_t>(0U, 6U);
    switch (op)
    {
        case 0U:
        {
            const auto task = fdp.ConsumeIntegralInRange<uint32_t>(0U, 12U);
            embrBootAppCheckIn(&app, task);
            if (task < effTasks)
            {
                checkedModel[task] = true;
            }
            break;
        }
        case 1U:
            stepAppService(board, app, bManaged, effTasks, checkedModel);
            break;
        case 2U:
        {
            const bool bGot = embrBootAppIsConfirmed(&app);
            const bool bWant =
                bManaged && !bFailRead &&
                (board.readConfirmedWord() != EMBR_BOOT_SLOT_WORD_ERASED);
            if (bGot != bWant)
            {
                std::abort();
            }
            break;
        }
        case 3U: stepAppConfirm(board, app, bManaged, bFailRead); break;
        case 4U:
        {
            embrBootAppClearCrashes(&app);
            if (bManaged && (!embrBootMailboxIsValid(&board.mailbox()) ||
                             (board.mailbox().crashCount != 0U)))
            {
                std::abort();
            }
            break;
        }
        case 5U:
        {
            const int  resetsBefore = board.resets;
            const auto fault        = fdp.ConsumeIntegral<uint32_t>();
            embrBootAppFaultReset(&app, fault);
            if (board.resets != (resetsBefore + 1))
            {
                std::abort();
            }
            if (bManaged && (!embrBootMailboxIsValid(&board.mailbox()) ||
                             (board.mailbox().faultRecorded != 1U) ||
                             (board.mailbox().lastFault != fault)))
            {
                std::abort();
            }
            break;
        }
        case 6U:
        {
            const int resetsBefore = board.resets;
            embrBootAppEnterBootloader(&app);
            if (!bManaged)
            {
                if (board.resets != resetsBefore)
                {
                    std::abort();
                }
            }
            else if ((board.resets != (resetsBefore + 1)) ||
                     !embrBootMailboxIsValid(&board.mailbox()) ||
                     ((board.mailbox().requests &
                       EMBR_BOOT_MAILBOX_REQ_ENTER_BOOTLOADER) == 0U))
            {
                std::abort();
            }
            break;
        }
        default: break;
    }
    if (board.bOutOfRange)
    {
        std::abort();
    }
}

void
configureFuzzAppBoard
(
    FuzzedDataProvider &fdp,
    FuzzAppBoard       &board,
    bool               &bFailReadOut,
    bool               &bValidInfoOut,
    bool               &bFromSlotOut
)
{
    const bool bDedicatedState = fdp.ConsumeBool();
    uint16_t   stride          = 4U;
    uint16_t   granule         = 4U;
    if (bDedicatedState)
    {
        static constexpr uint16_t kStrides[]  = {0U, 4U, 8U, 16U, 256U};
        static constexpr uint16_t kGranules[] = {0U, 4U, 8U, 256U, 512U};
        // Any pair, a stride below the granule included (the ESP32's 4 / 256).
        stride  = fdp.PickValueInArray(kStrides);
        granule = fdp.PickValueInArray(kGranules);
    }
    else
    {
        static constexpr uint16_t kInlineStrides[] = {0U, 4U, 8U, 16U};
        stride  = fdp.PickValueInArray(kInlineStrides);
        granule = (stride >= 8U) ? 8U : 4U;
    }

    const uintptr_t stateAddr =
        bDedicatedState ? board.stateBufferAddress() : 0U;
    const bool bCustomRead   = fdp.ConsumeBool();
    const bool bAllowProgram = fdp.ConsumeBool();
    const bool bConfirmHook  = fdp.ConsumeBool();
    const bool bConfirmRes   = fdp.ConsumeBool();
    const bool bFailProgram  = fdp.ConsumeBool();
    bFailReadOut             = bCustomRead && fdp.ConsumeBool();

    board.configure(
        stateAddr, stride, granule, bCustomRead, bAllowProgram, bConfirmHook,
        bConfirmRes, bFailProgram, bFailReadOut
    );

    bValidInfoOut = fdp.ConsumeBool();
    if (!bValidInfoOut)
    {
        board.info().crc ^= 1U;
    }
    bFromSlotOut = fdp.ConsumeBool();
    if (!bFromSlotOut)
    {
        board.setVectorTable(0x08000000U);
    }

    const auto initialWordMode = fdp.ConsumeIntegralInRange<uint32_t>(0U, 2U);
    if (initialWordMode == 1U)
    {
        board.writeConfirmedWord(EMBR_BOOT_SLOT_SET_CONFIRMED);
    }
    else if (initialWordMode == 2U)
    {
        board.writeConfirmedWord(0xFFFF1234U);
    }

    if (fdp.ConsumeBool())
    {
        board.mailbox().magic = 0U;
    }
    else
    {
        board.mailbox().resetCause = fdp.ConsumeIntegral<uint32_t>();
        board.mailbox().crashCount =
            fdp.ConsumeIntegralInRange<uint32_t>(0U, 5U);
        embrBootMailboxSeal(&board.mailbox());
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput // NOLINT(readability-identifier-naming)
    (
        const uint8_t *pData,
        size_t         size
    )
{
    FuzzedDataProvider fdp(pData, size);

    FuzzAppBoard board;
    bool         bFailRead  = false;
    bool         bValidInfo = false;
    bool         bFromSlot  = false;
    configureFuzzAppBoard(fdp, board, bFailRead, bValidInfo, bFromSlot);

    const auto taskCount =
        fdp.ConsumeIntegralInRange<uint32_t>(0U, EMBR_BOOT_APP_MAX_TASKS + 4U);
    const embrBootAppConfig_t cfg = board.config(taskCount);
    embrBootApp_t             app{};
    const bool                bManaged = embrBootAppInit(&app, &cfg);
    if (bManaged != (bFromSlot && bValidInfo))
    {
        std::abort();
    }

    const uint32_t effTasks =
        std::min<uint32_t>(taskCount, EMBR_BOOT_APP_MAX_TASKS);
    std::array<bool, EMBR_BOOT_APP_MAX_TASKS> checkedModel{};

    const auto ops = fdp.ConsumeIntegralInRange<size_t>(0U, 40U);
    for (size_t i = 0U; (i < ops) && (fdp.remaining_bytes() > 0U); ++i)
    {
        stepAppOp(fdp, board, app, bManaged, bFailRead, effTasks, checkedModel);
    }

    return 0;
}
