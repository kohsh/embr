/**
 * @file BootAppTest.cpp
 * @brief A-*: the app's side of the contract (embr::boot_app) on a fake
 *        port: managed or not, watchdog rounds, confirmation, the crash
 *        count, fault records and the request for update mode.
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/app/boot_app.h>
#include <embr/boot/contract/mailbox.h>
#include <embr/boot/contract/slot_layout.h>

/* ==== Standard Library Includes =========================================== */
#include <gtest/gtest.h>

#include <array>
#include <cstdint>

namespace
{

/** @brief A slot, an info block, a mailbox and a platform, all in RAM. */
class FakeBoard
{
  public:
    FakeBoard()
    {
        m_slot.fill(EMBR_BOOT_SLOT_WORD_ERASED);
        m_info.magic             = EMBR_BOOT_INFO_BLOCK_MAGIC;
        m_info.bootloaderVersion = 0x01020003U;
        m_info.protocolVersion   = 0x00010000U;
        m_info.capabilities      = 0x5U;
        m_info.boardId           = 0x0F411E01U;
        m_info.crc               = embrBootInfoBlockComputeCrc(&m_info);
        embrBootMailboxReset(&m_mailbox);
        m_vectorTable = slotAddress() + EMBR_BOOT_SLOT_OFF_BODY;

        m_port.pfnProgramWord  = &FakeBoard::programWord;
        m_port.pfnWatchdogKick = &FakeBoard::watchdogKick;
        m_port.pfnReset        = &FakeBoard::reset;
        m_port.pfnVectorTable  = &FakeBoard::vectorTable;
        m_port.pCtx            = this;
    }

    [[nodiscard]] embrBootAppConfig_t config(
        uint32_t taskCount = 3U
    )
    {
        return {
            .pSlot      = m_slot.data(),
            .pInfoBlock = &m_info,
            .pMailbox   = &m_mailbox,
            .taskCount  = taskCount,
            .pPort      = &m_port,
        };
    }

    [[nodiscard]] uintptr_t slotAddress() const
    {
        return reinterpret_cast<uintptr_t>(m_slot.data());
    }

    [[nodiscard]] uint32_t slotWord(
        uint32_t offset
    ) const
    {
        return m_slot[offset / 4U];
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

    int kicks{0};
    int resets{0};
    int programs{0};

  private:
    static FakeBoard &self(
        void *pCtx
    )
    {
        return *static_cast<FakeBoard *>(pCtx);
    }

    static bool programWord(
        void     *pCtx,
        uintptr_t address,
        uint32_t  value
    )
    {
        FakeBoard &b     = self(pCtx);
        uint32_t  &word  = b.m_slot.at((address - b.slotAddress()) / 4U);
        b.programs      += 1;
        word            &= value; // flash only clears bits
        return word == value;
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

    std::array<uint32_t, 0x400U / 4U> m_slot{};
    embrBootInfoBlock_t               m_info{};
    embrBootMailbox_t                 m_mailbox{};
    uintptr_t                         m_vectorTable{0U};
    embrBootAppPort_t                 m_port{};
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
