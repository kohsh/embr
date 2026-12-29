/**
 * @file BootAppTest.cpp
 * @brief A-*: the app's side of the contract (embr::boot_app) on a fake
 *        port: managed or not, watchdog rounds, confirmation, the crash
 *        count, fault records, strided state words, custom read/confirm hooks,
 *        and the request for update mode.
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/app/boot_app.h>
#include <embr/boot/contract/mailbox.h>
#include <embr/boot/contract/slot_layout.h>

/* ==== Standard Library Includes =========================================== */
#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

namespace
{

/** @brief A slot, an info block, a mailbox and a platform, all in RAM. */
class FakeBoard
{
  public:
    FakeBoard()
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

        m_port.pfnProgram      = &FakeBoard::program;
        m_port.pfnRead         = nullptr;
        m_port.pfnWatchdogKick = &FakeBoard::watchdogKick;
        m_port.pfnReset        = &FakeBoard::reset;
        m_port.pfnVectorTable  = &FakeBoard::vectorTable;
        m_port.pfnOnConfirm    = nullptr;
        m_port.pCtx            = this;
    }

    [[nodiscard]] embrBootAppConfig_t config(
        uint32_t taskCount = 3U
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

    [[nodiscard]] uint32_t slotWord(
        uint32_t offset
    ) const
    {
        const auto alignOff = static_cast<size_t>(
            slotAddress() - reinterpret_cast<uintptr_t>(m_slot.data())
        );
        return readLe32(&m_slot.at(alignOff + offset));
    }

    [[nodiscard]] uint32_t stateBufferWord(
        uint32_t offset
    ) const
    {
        const auto alignOff = static_cast<size_t>(
            stateBufferAddress() - reinterpret_cast<uintptr_t>(m_state.data())
        );
        return readLe32(&m_state.at(alignOff + offset));
    }

    void configureGeometry(
        uintptr_t stateAddress,
        uint16_t  stride,
        uint16_t  granule
    )
    {
        m_stateAddress        = stateAddress;
        m_stateWordStride     = stride;
        m_programGranuleBytes = granule;
    }

    void enableCustomHooks(
        bool bRead,
        bool bConfirmHook,
        bool bConfirmResult = true
    )
    {
        m_port.pfnRead      = bRead ? &FakeBoard::read : nullptr;
        m_port.pfnOnConfirm = bConfirmHook ? &FakeBoard::onConfirm : nullptr;
        m_onConfirmResult   = bConfirmResult;
    }

    embrBootInfoBlock_t &info()
    {
        return m_info;
    }
    embrBootMailbox_t &mailbox()
    {
        return m_mailbox;
    }
    void runFrom(
        uintptr_t vectorTable
    )
    {
        m_vectorTable = vectorTable;
    }

    std::vector<size_t> programLengths;
    int                 kicks{0};
    int                 resets{0};
    int                 programs{0};
    int                 reads{0};
    int                 confirmHooks{0};

  private:
    static FakeBoard &self(
        void *pCtx
    )
    {
        return *static_cast<FakeBoard *>(pCtx);
    }

    static uint32_t readLe32(
        const uint8_t *pBytes
    )
    {
        return static_cast<uint32_t>(pBytes[0]) |
               (static_cast<uint32_t>(pBytes[1]) << 8U) |
               (static_cast<uint32_t>(pBytes[2]) << 16U) |
               (static_cast<uint32_t>(pBytes[3]) << 24U);
    }

    uint8_t *resolvePtr(
        uintptr_t address,
        size_t    len
    )
    {
        if (address >= slotAddress() &&
            (address + len) <= (slotAddress() + 0x400U))
        {
            return m_slot.data() +
                   (slotAddress() -
                    reinterpret_cast<uintptr_t>(m_slot.data())) +
                   (address - slotAddress());
        }
        if (address >= stateBufferAddress() &&
            (address + len) <= (stateBufferAddress() + 0x800U))
        {
            return m_state.data() +
                   (stateBufferAddress() -
                    reinterpret_cast<uintptr_t>(m_state.data())) +
                   (address - stateBufferAddress());
        }
        return nullptr;
    }

    static bool program(
        void          *pCtx,
        uintptr_t      address,
        const uint8_t *pData,
        size_t         len
    )
    {
        FakeBoard &b    = self(pCtx);
        uint8_t   *pDst = b.resolvePtr(address, len);
        if (pDst == nullptr || pData == nullptr || len == 0U)
        {
            return false;
        }
        // bl_hal.h: whole granules, aligned, or one state word's own bytes.
        const uint16_t granule =
            (b.m_programGranuleBytes != 0U) ? b.m_programGranuleBytes : 4U;
        const uint16_t stride =
            (b.m_stateWordStride != 0U) ? b.m_stateWordStride : 4U;
        const bool bGranules =
            (address % granule) == 0U && (len % granule) == 0U;
        const bool bStateWord =
            address >= b.m_stateAddress &&
            ((address - b.m_stateAddress) % stride) == 0U &&
            (address - b.m_stateAddress) <
                embrBootSlotStateOffset(EMBR_BOOT_STATE_IDX_COUNT, stride) &&
            len == embrBootSlotStateProgramBytes(granule, stride);
        if (!bGranules && !bStateWord)
        {
            return false;
        }
        b.programs += 1;
        b.programLengths.push_back(len);
        for (size_t i = 0U; i < len; ++i)
        {
            pDst[i] &= pData[i]; // flash only clears bits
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
        FakeBoard     &b    = self(pCtx);
        const uint8_t *pSrc = b.resolvePtr(address, len);
        if (pSrc == nullptr || pOut == nullptr)
        {
            return false;
        }
        b.reads += 1;
        std::memcpy(pOut, pSrc, len);
        return true;
    }

    static void watchdogKick(
        void *pCtx
    )
    {
        self(pCtx).kicks += 1;
    }
    static void reset(
        void *pCtx
    )
    {
        self(pCtx).resets += 1;
    }
    static uintptr_t vectorTable(
        void *pCtx
    )
    {
        return self(pCtx).m_vectorTable;
    }
    static bool onConfirm(
        void *pCtx
    )
    {
        FakeBoard &b    = self(pCtx);
        b.confirmHooks += 1;
        return b.m_onConfirmResult;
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
    bool                               m_onConfirmResult{true};
};

class BootApp : public ::testing::Test
{
  protected:
    bool init(
        uint32_t taskCount = 3U
    )
    {
        const embrBootAppConfig_t cfg = m_board.config(taskCount);
        return embrBootAppInit(&m_app, &cfg);
    }

    FakeBoard     m_board;
    embrBootApp_t m_app{};
};

} // namespace

TEST_F(
    BootApp,
    A01_ManagedFromTheSlotUnderAValidBootloader
)
{
    EXPECT_TRUE(init());
    EXPECT_TRUE(embrBootAppIsManaged(&m_app));
    ASSERT_NE(embrBootAppInfo(&m_app), nullptr);
    EXPECT_EQ(embrBootAppInfo(&m_app)->bootloaderVersion, 0x01020003U);
}

TEST_F(
    BootApp,
    A02_UnmanagedWhenRunningFromElsewhere
)
{
    m_board.runFrom(0x08000000U);
    EXPECT_FALSE(init());
    EXPECT_EQ(embrBootAppInfo(&m_app), nullptr);
    EXPECT_FALSE(embrBootAppConfirm(&m_app));
    EXPECT_EQ(m_board.programs, 0);
    embrBootAppEnterBootloader(&m_app);
    EXPECT_EQ(m_board.resets, 0);
    EXPECT_EQ(m_board.mailbox().requests, 0U);
}

TEST_F(
    BootApp,
    A03_UnmanagedWithoutAValidInfoBlock
)
{
    m_board.info().crc ^= 1U;
    EXPECT_FALSE(init());
}

TEST_F(
    BootApp,
    A04_ResetCauseComesFromTheMailbox
)
{
    m_board.mailbox().resetCause = EMBR_BOOT_RESET_WATCHDOG;
    embrBootMailboxSeal(&m_board.mailbox());
    ASSERT_TRUE(init());
    EXPECT_EQ(embrBootAppResetCause(&m_app), EMBR_BOOT_RESET_WATCHDOG);
}

TEST_F(
    BootApp,
    A05_AnInvalidMailboxGivesNoResetCause
)
{
    m_board.mailbox().resetCause = EMBR_BOOT_RESET_WATCHDOG; // CRC now stale
    ASSERT_TRUE(init());
    EXPECT_EQ(embrBootAppResetCause(&m_app), 0U);
}

TEST_F(
    BootApp,
    A06_TheWatchdogIsFedOnlyOnceEveryTaskCheckedIn
)
{
    ASSERT_TRUE(init(3U));
    embrBootAppCheckIn(&m_app, 0U);
    embrBootAppCheckIn(&m_app, 2U);
    EXPECT_FALSE(embrBootAppService(&m_app));
    EXPECT_EQ(m_board.kicks, 0);
    embrBootAppCheckIn(&m_app, 1U);
    EXPECT_TRUE(embrBootAppService(&m_app));
    EXPECT_EQ(m_board.kicks, 1);
    // A new round: nobody has checked in since the feed.
    EXPECT_FALSE(embrBootAppService(&m_app));
    EXPECT_EQ(m_board.kicks, 1);
}

TEST_F(
    BootApp,
    A07_CheckInsOutsideTheTaskCountAreIgnored
)
{
    ASSERT_TRUE(init(1U));
    embrBootAppCheckIn(&m_app, 5U);
    EXPECT_FALSE(embrBootAppService(&m_app));
    embrBootAppCheckIn(&m_app, 0U);
    EXPECT_TRUE(embrBootAppService(&m_app));
}

TEST_F(
    BootApp,
    A08_UnmanagedRoundsRunWithoutFeeding
)
{
    m_board.runFrom(0x08000000U);
    EXPECT_FALSE(init(1U));
    embrBootAppCheckIn(&m_app, 0U);
    EXPECT_TRUE(embrBootAppService(&m_app));
    EXPECT_EQ(m_board.kicks, 0);
}

TEST_F(
    BootApp,
    A09_ConfirmProgramsTheWordOnceAndClearsTheFirstBootRequest
)
{
    m_board.mailbox().requests = EMBR_BOOT_MAILBOX_REQ_FIRST_BOOT_AFTER_UPDATE;
    embrBootMailboxSeal(&m_board.mailbox());
    ASSERT_TRUE(init());
    EXPECT_FALSE(embrBootAppIsConfirmed(&m_app));
    EXPECT_TRUE(embrBootAppConfirm(&m_app));
    EXPECT_EQ(
        m_board.slotWord(EMBR_BOOT_SLOT_OFF_CONFIRMED),
        EMBR_BOOT_SLOT_SET_CONFIRMED
    );
    EXPECT_EQ(m_board.mailbox().requests, 0U);
    EXPECT_TRUE(embrBootMailboxIsValid(&m_board.mailbox()));
    EXPECT_TRUE(embrBootAppConfirm(&m_app));
    EXPECT_EQ(m_board.programs, 1);
}

TEST_F(
    BootApp,
    A10_ClearCrashesKeepsTheMailboxValid
)
{
    m_board.mailbox().crashCount = 3U;
    embrBootMailboxSeal(&m_board.mailbox());
    ASSERT_TRUE(init());
    embrBootAppClearCrashes(&m_app);
    EXPECT_EQ(m_board.mailbox().crashCount, 0U);
    EXPECT_TRUE(embrBootMailboxIsValid(&m_board.mailbox()));
}

TEST_F(
    BootApp,
    A11_AFaultIsRecordedThenTheChipResets
)
{
    ASSERT_TRUE(init());
    embrBootAppFaultReset(&m_app, 0x00008200U);
    EXPECT_EQ(m_board.mailbox().faultRecorded, 1U);
    EXPECT_EQ(m_board.mailbox().lastFault, 0x00008200U);
    EXPECT_TRUE(embrBootMailboxIsValid(&m_board.mailbox()));
    EXPECT_EQ(m_board.resets, 1);
}

TEST_F(
    BootApp,
    A12_UnmanagedAFaultOnlyResets
)
{
    m_board.runFrom(0x08000000U);
    EXPECT_FALSE(init());
    embrBootAppFaultReset(&m_app, 0x00008200U);
    EXPECT_EQ(m_board.mailbox().faultRecorded, 0U);
    EXPECT_EQ(m_board.resets, 1);
}

TEST_F(
    BootApp,
    A13_TheTouchRequestsUpdateModeThenResets
)
{
    ASSERT_TRUE(init());
    embrBootAppEnterBootloader(&m_app);
    EXPECT_NE(
        m_board.mailbox().requests & EMBR_BOOT_MAILBOX_REQ_ENTER_BOOTLOADER, 0U
    );
    EXPECT_TRUE(embrBootMailboxIsValid(&m_board.mailbox()));
    EXPECT_EQ(m_board.resets, 1);
}

TEST_F(
    BootApp,
    A14_AnInvalidMailboxIsReplacedBeforeAChange
)
{
    m_board.mailbox().magic = 0U;
    ASSERT_TRUE(init());
    embrBootAppEnterBootloader(&m_app);
    EXPECT_TRUE(embrBootMailboxIsValid(&m_board.mailbox()));
    EXPECT_EQ(
        m_board.mailbox().requests, EMBR_BOOT_MAILBOX_REQ_ENTER_BOOTLOADER
    );
}

TEST_F(
    BootApp,
    A15_StridedStateAndGranulePaddingForEccAndQspi
)
{
    // 8-byte double-word inline state (STM32G4 style).
    m_board.configureGeometry(
        m_board.slotAddress() + EMBR_BOOT_SLOT_OFF_STATE, 8U, 8U
    );
    ASSERT_TRUE(init());
    EXPECT_TRUE(embrBootAppConfirm(&m_app));
    const uint32_t g4Off =
        EMBR_BOOT_SLOT_OFF_STATE +
        embrBootSlotStateOffset(EMBR_BOOT_STATE_IDX_CONFIRMED, 8U);
    EXPECT_EQ(m_board.slotWord(g4Off), EMBR_BOOT_SLOT_SET_CONFIRMED);
    EXPECT_EQ(m_board.slotWord(g4Off + 4U), EMBR_BOOT_SLOT_WORD_ERASED);
    ASSERT_EQ(m_board.programLengths.size(), 1U);
    EXPECT_EQ(m_board.programLengths[0], 8U);

    // 256-byte page in dedicated state sector (RP2350 / ESP32 style).
    FakeBoard qspiBoard;
    qspiBoard.configureGeometry(qspiBoard.stateBufferAddress(), 256U, 256U);
    const embrBootAppConfig_t qspiCfg = qspiBoard.config();
    embrBootApp_t             qspiApp{};
    ASSERT_TRUE(embrBootAppInit(&qspiApp, &qspiCfg));
    EXPECT_TRUE(embrBootAppConfirm(&qspiApp));
    const uint32_t qspiOff =
        embrBootSlotStateOffset(EMBR_BOOT_STATE_IDX_CONFIRMED, 256U);
    EXPECT_EQ(qspiBoard.stateBufferWord(qspiOff), EMBR_BOOT_SLOT_SET_CONFIRMED);
    EXPECT_EQ(
        qspiBoard.stateBufferWord(qspiOff + 4U), EMBR_BOOT_SLOT_WORD_ERASED
    );
    ASSERT_EQ(qspiBoard.programLengths.size(), 1U);
    EXPECT_EQ(qspiBoard.programLengths[0], 256U);

    // 256-byte page, 4-byte state words (ESP32 style): the word's own 4 bytes,
    // at its 4-byte step, never a page over its neighbours.
    FakeBoard espBoard;
    espBoard.configureGeometry(espBoard.stateBufferAddress(), 4U, 256U);
    const embrBootAppConfig_t espCfg = espBoard.config();
    embrBootApp_t             espApp{};
    ASSERT_TRUE(embrBootAppInit(&espApp, &espCfg));
    EXPECT_TRUE(embrBootAppConfirm(&espApp));
    const uint32_t espOff =
        embrBootSlotStateOffset(EMBR_BOOT_STATE_IDX_CONFIRMED, 4U);
    EXPECT_EQ(espBoard.stateBufferWord(espOff), EMBR_BOOT_SLOT_SET_CONFIRMED);
    EXPECT_EQ(
        espBoard.stateBufferWord(espOff + 4U), EMBR_BOOT_SLOT_WORD_ERASED
    );
    ASSERT_EQ(espBoard.programLengths.size(), 1U);
    EXPECT_EQ(espBoard.programLengths[0], 4U);
}

TEST_F(
    BootApp,
    A16_CustomReadAndOnConfirmHook
)
{
    m_board.configureGeometry(m_board.stateBufferAddress(), 256U, 256U);
    m_board.enableCustomHooks(true, true, false);
    ASSERT_TRUE(init());
    EXPECT_FALSE(embrBootAppConfirm(&m_app));
    EXPECT_EQ(m_board.confirmHooks, 1);
    EXPECT_GT(m_board.reads, 0);

    m_board.enableCustomHooks(true, true, true);
    ASSERT_TRUE(init());
    EXPECT_TRUE(embrBootAppConfirm(&m_app));
    EXPECT_EQ(m_board.confirmHooks, 2);
    EXPECT_EQ(m_board.programs, 1);
}

TEST(
    SlotLayout,
    AStateWordIsProgrammedWithTheSmallerOfGranuleAndStride
)
{
    EXPECT_EQ(embrBootSlotStateProgramBytes(4U, 4U), 4U);
    EXPECT_EQ(embrBootSlotStateProgramBytes(256U, 4U), 4U);
    EXPECT_EQ(embrBootSlotStateProgramBytes(4U, 256U), 4U);
    EXPECT_EQ(embrBootSlotStateProgramBytes(8U, 256U), 8U);
    // 0 is the default, 4, for either.
    EXPECT_EQ(embrBootSlotStateProgramBytes(0U, 256U), 4U);
    EXPECT_EQ(embrBootSlotStateProgramBytes(256U, 0U), 4U);
    EXPECT_EQ(embrBootSlotStateProgramBytes(0U, 0U), 4U);
}
