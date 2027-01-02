/**
 * @file DriverFakes.h
 * @brief Shared fake HAL and OS objects for driver unit tests and fuzz
 *        harnesses.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/gpio.h>
#include <embr/hal/pwm.h>
#include <embr/hal/quad_timer.h>
#include <embr/hal/spi.h>
#include <embr/hal/uart.h>
#include <embr/hal/usb_pcd.h>
#include <embr/os/host.h>
#include <embr/os/kernel.h>
#include <embr/os/task.h>
#include <embr/os/time.h>

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace embr::drv::test
{

/**
 * @brief The host's kernel, for one test at a time: its clock stands still, and a driver that
 *        waits gets what onWait does, or else runs into its timeout.
 */
class FakeOs
{
  public:
    static constexpr uint32_t kSignal = 0x10U;

    /** @brief What happens while the driver waits, as an interrupt. */
    std::function<void()> onWait;

    explicit FakeOs(
        bool bRunning = false
    )
    {
        embrOsHostClockTakeOver();
        embrOsHostOnWait(&FakeOs::aboutToWait, this);
        setRunning(bRunning);
    }

    ~FakeOs()
    {
        embrOsHostSetRunning(true);
        embrOsHostOnWait(nullptr, nullptr);
        (void)signals();
        embrOsHostClockGiveBack();
    }

    FakeOs(const FakeOs &)            = delete;
    FakeOs &operator=(const FakeOs &) = delete;

    static void setRunning(
        bool bRunning
    )
    {
        embrOsHostSetRunning(bRunning);
    }

    /** @brief The task of this test, for a driver to signal. */
    static embrOsTaskRef_t task()
    {
        const bool bRunning = embrOsCanWait();
        embrOsHostSetRunning(true);
        embrOsTaskRef_t self = embrOsTaskSelf();
        embrOsHostSetRunning(bRunning);
        return self;
    }

    /** @brief The signals that it has got since the last time. */
    static uint32_t signals()
    {
        const bool bRunning = embrOsCanWait();
        embrOsHostSetRunning(true);
        uint32_t             bits = 0U;
        const embrOsStatus_t status =
            embrOsTaskWaitSignal(EMBR_OS_SIGNALS_ALL, &bits, 0U);
        embrOsHostSetRunning(bRunning);
        return status == EMBR_OS_OK ? bits : 0U;
    }

  private:
    static void aboutToWait(
        void *pCtx
    )
    {
        const auto *pSelf = static_cast<const FakeOs *>(pCtx);
        if (pSelf->onWait)
        {
            pSelf->onWait();
        }
        embrOsHostClockAdvance(1000U); // Past any driver's timeout
    }
};

struct FakeGpio
{
    bool              bLevel = true;
    std::vector<bool> writes;

    static bool readPin(
        void *pCtx
    )
    {
        return static_cast<FakeGpio *>(pCtx)->bLevel;
    }

    static void writePin(
        void *pCtx,
        bool  bHigh
    )
    {
        auto *pSelf   = static_cast<FakeGpio *>(pCtx);
        pSelf->bLevel = bHigh;
        pSelf->writes.push_back(bHigh);
    }

    embrHalGpio_t asHal()
    {
        static const embrHalGpioOps_t kOps = {
            .read  = &FakeGpio::readPin,
            .write = &FakeGpio::writePin,
        };
        return embrHalGpio_t{.pOps = &kOps, .pCtx = this};
    }
};

struct FakePwm
{
    bool     bStarted     = false;
    bool     bStartResult = true;
    uint16_t lastDuty     = 0U;
    int      setCalls     = 0;

    static bool start(
        void *pCtx
    )
    {
        auto *pSelf     = static_cast<FakePwm *>(pCtx);
        pSelf->bStarted = pSelf->bStartResult;
        return pSelf->bStartResult;
    }

    static void setDuty(
        void    *pCtx,
        uint16_t duty
    )
    {
        auto *pSelf     = static_cast<FakePwm *>(pCtx);
        pSelf->lastDuty = duty;
        pSelf->setCalls++;
    }

    embrHalPwm_t asHal()
    {
        static const embrHalPwmOps_t kOps = {
            .start          = &FakePwm::start,
            .setDuty        = &FakePwm::setDuty,
            .getFrequencyHz = nullptr,
        };
        return embrHalPwm_t{.pOps = &kOps, .pCtx = this};
    }
};

struct FakeQuadTimer
{
    bool     bStarted     = false;
    bool     bStartResult = true;
    uint16_t count        = 0U;

    static bool start(
        void *pCtx
    )
    {
        auto *pSelf     = static_cast<FakeQuadTimer *>(pCtx);
        pSelf->bStarted = pSelf->bStartResult;
        return pSelf->bStartResult;
    }

    static uint16_t getCount(
        void *pCtx
    )
    {
        return static_cast<FakeQuadTimer *>(pCtx)->count;
    }

    static void setCount(
        void    *pCtx,
        uint16_t c
    )
    {
        static_cast<FakeQuadTimer *>(pCtx)->count = c;
    }

    embrHalQuadTimer_t asHal()
    {
        static const embrHalQuadTimerOps_t kOps = {
            .start    = &FakeQuadTimer::start,
            .getCount = &FakeQuadTimer::getCount,
            .setCount = &FakeQuadTimer::setCount,
        };
        return embrHalQuadTimer_t{.pOps = &kOps, .pCtx = this};
    }
};

struct FakeSpiTx
{
    bool                 bDcIsData = false;
    bool                 bCsWasLow = false;
    bool                 bViaDma   = false;
    std::vector<uint8_t> bytes;
};

struct FakeSpi
{
    FakeGpio              *pCs    = nullptr;
    FakeGpio              *pDc    = nullptr;
    bool                   bDmaOk = true;
    std::vector<FakeSpiTx> transfers;

    static bool transmit(
        void          *pCtx,
        const uint8_t *pData,
        uint16_t       len,
        uint32_t       timeoutMs
    )
    {
        (void)timeoutMs;
        auto *pSelf = static_cast<FakeSpi *>(pCtx);
        pSelf->transfers.push_back(
            FakeSpiTx{
                .bDcIsData =
                    (pSelf->pDc != nullptr) ? pSelf->pDc->bLevel : true,
                .bCsWasLow =
                    (pSelf->pCs != nullptr) ? (!pSelf->pCs->bLevel) : false,
                .bViaDma = false,
                .bytes   = std::vector<uint8_t>(pData, pData + len),
            }
        );
        return true;
    }

    static bool transmitDma(
        void          *pCtx,
        const uint8_t *pData,
        uint16_t       len
    )
    {
        auto *pSelf = static_cast<FakeSpi *>(pCtx);
        if (!pSelf->bDmaOk)
        {
            return false;
        }
        pSelf->transfers.push_back(
            FakeSpiTx{
                .bDcIsData =
                    (pSelf->pDc != nullptr) ? pSelf->pDc->bLevel : true,
                .bCsWasLow =
                    (pSelf->pCs != nullptr) ? (!pSelf->pCs->bLevel) : false,
                .bViaDma = true,
                .bytes   = std::vector<uint8_t>(pData, pData + len),
            }
        );
        return true;
    }

    embrHalSpi_t asHal()
    {
        static const embrHalSpiOps_t kOps = {
            .transmit    = &FakeSpi::transmit,
            .transmitDma = &FakeSpi::transmitDma,
            .transfer    = nullptr,
            .start       = nullptr,
            .cancel      = nullptr,
        };
        return embrHalSpi_t{.pOps = &kOps, .pCtx = this};
    }
};

struct FakeUart
{
    bool                 bRxIrqOk      = true;
    bool                 bBlockingOk   = true;
    bool                 bRxIrqEnabled = false;
    bool                 bTxIrqEnabled = false;
    int                  blockingCalls = 0;
    std::vector<uint8_t> blockingTx;
    std::vector<uint8_t> isrTx;

    static bool enableRxIrq(
        void *pCtx
    )
    {
        auto *pSelf          = static_cast<FakeUart *>(pCtx);
        pSelf->bRxIrqEnabled = pSelf->bRxIrqOk;
        return pSelf->bRxIrqOk;
    }

    static void setTxIrq(
        void *pCtx,
        bool  bEnable
    )
    {
        static_cast<FakeUart *>(pCtx)->bTxIrqEnabled = bEnable;
    }

    static bool transmitBlocking(
        void          *pCtx,
        const uint8_t *pData,
        uint16_t       len,
        uint32_t       timeoutMs
    )
    {
        (void)timeoutMs;
        auto *pSelf = static_cast<FakeUart *>(pCtx);
        pSelf->blockingCalls++;
        if (!pSelf->bBlockingOk)
        {
            return false;
        }
        pSelf->blockingTx.insert(pSelf->blockingTx.end(), pData, pData + len);
        return true;
    }

    static void writeByteIsr(
        void   *pCtx,
        uint8_t byte
    )
    {
        static_cast<FakeUart *>(pCtx)->isrTx.push_back(byte);
    }

    embrHalUart_t asHal()
    {
        static const embrHalUartOps_t kOps = {
            .enableRxIrq      = &FakeUart::enableRxIrq,
            .setTxIrq         = &FakeUart::setTxIrq,
            .transmitBlocking = &FakeUart::transmitBlocking,
            .writeByteIsr     = &FakeUart::writeByteIsr,
            .startTransmit    = nullptr,
            .cancelTransmit   = nullptr,
            .startReceive     = nullptr,
            .receive          = nullptr,
            .takeOverrun      = nullptr,
            .stopReceive      = nullptr,
        };
        return embrHalUart_t{.pOps = &kOps, .pCtx = this};
    }
};

struct FakeUsbTx
{
    uint8_t              epAddr = 0U;
    std::vector<uint8_t> data;
};

struct FakeUsbPcd
{
    bool                   bPresent     = true;
    bool                   bStartResult = true;
    bool                   bTransmitOk  = true;
    bool                   bStarted     = false;
    uint8_t                address      = 0U;
    uint32_t               uid[3] = {0x11223344U, 0x55667788U, 0x99AABBCCU};
    std::vector<uint8_t>   openedEps;
    std::vector<uint8_t>   closedEps;
    std::vector<uint8_t>   flushedEps;
    std::vector<uint8_t>   stalledEps;
    std::vector<uint8_t>   clearedStallEps;
    std::vector<FakeUsbTx> txLog;
    uint8_t               *pArmedRxBuf    = nullptr;
    uint32_t               armedRxMax     = 0U;
    uint32_t               lastRxCount    = 0U;
    uint8_t               *pEp0RxBuf      = nullptr;
    uint32_t               ep0RxMax       = 0U;
    uint32_t               ep0LastRxCount = 0U;

    static bool isPresent(
        void *pCtx
    )
    {
        return static_cast<FakeUsbPcd *>(pCtx)->bPresent;
    }

    static bool start(
        void *pCtx
    )
    {
        auto *pSelf     = static_cast<FakeUsbPcd *>(pCtx);
        pSelf->bStarted = pSelf->bStartResult;
        return pSelf->bStartResult;
    }

    static void setAddress(
        void   *pCtx,
        uint8_t addr
    )
    {
        static_cast<FakeUsbPcd *>(pCtx)->address = addr;
    }

    static void epOpen(
        void              *pCtx,
        uint8_t            ep,
        uint16_t           maxPkt,
        embrHalUsbEpType_t type
    )
    {
        (void)maxPkt;
        (void)type;
        static_cast<FakeUsbPcd *>(pCtx)->openedEps.push_back(ep);
    }

    static void epClose(
        void   *pCtx,
        uint8_t ep
    )
    {
        static_cast<FakeUsbPcd *>(pCtx)->closedEps.push_back(ep);
    }

    static void epFlush(
        void   *pCtx,
        uint8_t ep
    )
    {
        static_cast<FakeUsbPcd *>(pCtx)->flushedEps.push_back(ep);
    }

    static void epSetStall(
        void   *pCtx,
        uint8_t ep
    )
    {
        static_cast<FakeUsbPcd *>(pCtx)->stalledEps.push_back(ep);
    }

    static void epClrStall(
        void   *pCtx,
        uint8_t ep
    )
    {
        static_cast<FakeUsbPcd *>(pCtx)->clearedStallEps.push_back(ep);
    }

    static bool epTransmit(
        void          *pCtx,
        uint8_t        ep,
        const uint8_t *pBuf,
        uint32_t       len
    )
    {
        auto *pSelf = static_cast<FakeUsbPcd *>(pCtx);
        if (!pSelf->bTransmitOk)
        {
            return false;
        }
        std::vector<uint8_t> payload;
        if (pBuf != nullptr && len > 0U)
        {
            payload.assign(pBuf, pBuf + len);
        }
        pSelf->txLog.push_back(
            FakeUsbTx{.epAddr = ep, .data = std::move(payload)}
        );
        return true;
    }

    static bool epReceive(
        void    *pCtx,
        uint8_t  ep,
        uint8_t *pBuf,
        uint32_t len
    )
    {
        auto *pSelf = static_cast<FakeUsbPcd *>(pCtx);
        if (ep == 0x01U)
        {
            pSelf->pArmedRxBuf = pBuf;
            pSelf->armedRxMax  = len;
        }
        else if (ep == 0x00U)
        {
            pSelf->pEp0RxBuf = pBuf;
            pSelf->ep0RxMax  = len;
        }
        return true;
    }

    static uint32_t epGetRxCount(
        void   *pCtx,
        uint8_t ep
    )
    {
        const auto *pSelf = static_cast<const FakeUsbPcd *>(pCtx);
        if (ep == 0x00U)
        {
            return pSelf->ep0LastRxCount;
        }
        return pSelf->lastRxCount;
    }

    static void getDeviceUid(
        void    *pCtx,
        uint32_t uidOut[3]
    )
    {
        const auto *pSelf = static_cast<const FakeUsbPcd *>(pCtx);
        uidOut[0]         = pSelf->uid[0];
        uidOut[1]         = pSelf->uid[1];
        uidOut[2]         = pSelf->uid[2];
    }

    embrHalUsbPcd_t asHal()
    {
        static const embrHalUsbPcdOps_t kOps = {
            .isHwPresent  = &FakeUsbPcd::isPresent,
            .start        = &FakeUsbPcd::start,
            .setAddress   = &FakeUsbPcd::setAddress,
            .epOpen       = &FakeUsbPcd::epOpen,
            .epClose      = &FakeUsbPcd::epClose,
            .epFlush      = &FakeUsbPcd::epFlush,
            .epSetStall   = &FakeUsbPcd::epSetStall,
            .epClrStall   = &FakeUsbPcd::epClrStall,
            .epTransmit   = &FakeUsbPcd::epTransmit,
            .epReceive    = &FakeUsbPcd::epReceive,
            .epGetRxCount = &FakeUsbPcd::epGetRxCount,
            .getDeviceUid = &FakeUsbPcd::getDeviceUid,
        };
        return embrHalUsbPcd_t{.pOps = &kOps, .pCtx = this};
    }
};

} // namespace embr::drv::test
