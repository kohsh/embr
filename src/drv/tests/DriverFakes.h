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
#include <embr/os/legacy.h>

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace embr::drv::test
{

struct FakeOs
{
    bool          bSchedulerRunning = false;
    uint32_t      totalDelayMs      = 0U;
    int           criticalDepth     = 0;
    int           semCount          = 0;
    int           mutexLocks        = 0;
    int           mutexUnlocks      = 0;
    int           taskNotifies      = 0;
    embrOsTask_t *pLastNotified     = nullptr;
    int           semsCreated       = 0;
    int           mutexesCreated    = 0;
    int           semToken          = 101;
    int           mutexToken        = 202;

    std::function<void()> onSemTake;

    static embrOsSem_t *semCreateBinary(
        void *pCtx
    )
    {
        auto *pSelf = static_cast<FakeOs *>(pCtx);
        pSelf->semsCreated++;
        return reinterpret_cast<embrOsSem_t *>(&pSelf->semToken);
    }

    static embrOsMutex_t *mutexCreate(
        void *pCtx
    )
    {
        auto *pSelf = static_cast<FakeOs *>(pCtx);
        pSelf->mutexesCreated++;
        return reinterpret_cast<embrOsMutex_t *>(&pSelf->mutexToken);
    }

    static void delayMs(
        void    *pCtx,
        uint32_t ms
    )
    {
        static_cast<FakeOs *>(pCtx)->totalDelayMs += ms;
    }

    static bool isSchedulerRunning(
        void *pCtx
    )
    {
        return static_cast<FakeOs *>(pCtx)->bSchedulerRunning;
    }

    static void enterCritical(
        void *pCtx
    )
    {
        static_cast<FakeOs *>(pCtx)->criticalDepth++;
    }

    static void exitCritical(
        void *pCtx
    )
    {
        static_cast<FakeOs *>(pCtx)->criticalDepth--;
    }

    static bool semTake(
        void        *pCtx,
        embrOsSem_t *pSem,
        uint32_t     timeoutMs
    )
    {
        (void)pSem;
        auto *pSelf = static_cast<FakeOs *>(pCtx);
        if (pSelf->semCount == 0 && timeoutMs > 0U && pSelf->onSemTake)
        {
            pSelf->onSemTake();
        }
        if (pSelf->semCount > 0)
        {
            pSelf->semCount--;
            return true;
        }
        return false;
    }

    static void semGive(
        void        *pCtx,
        embrOsSem_t *pSem
    )
    {
        (void)pSem;
        static_cast<FakeOs *>(pCtx)->semCount++;
    }

    static void semGiveFromIsr(
        void        *pCtx,
        embrOsSem_t *pSem
    )
    {
        (void)pSem;
        static_cast<FakeOs *>(pCtx)->semCount++;
    }

    static bool mutexLock(
        void          *pCtx,
        embrOsMutex_t *pMutex,
        uint32_t       timeoutMs
    )
    {
        (void)pMutex;
        (void)timeoutMs;
        static_cast<FakeOs *>(pCtx)->mutexLocks++;
        return true;
    }

    static void mutexUnlock(
        void          *pCtx,
        embrOsMutex_t *pMutex
    )
    {
        (void)pMutex;
        static_cast<FakeOs *>(pCtx)->mutexUnlocks++;
    }

    static void notifyTaskFromIsr(
        void         *pCtx,
        embrOsTask_t *pTask
    )
    {
        auto *pSelf = static_cast<FakeOs *>(pCtx);
        pSelf->taskNotifies++;
        pSelf->pLastNotified = pTask;
    }

    embrOs_t asOs()
    {
        static const embrOsOps_t kOps = {
            .isSchedulerRunning    = &FakeOs::isSchedulerRunning,
            .startScheduler        = nullptr,
            .nowMs                 = nullptr,
            .delayMs               = &FakeOs::delayMs,
            .delayUntilMs          = nullptr,
            .enterCritical         = &FakeOs::enterCritical,
            .exitCritical          = &FakeOs::exitCritical,
            .semCreateBinary       = &FakeOs::semCreateBinary,
            .semTake               = &FakeOs::semTake,
            .semGive               = &FakeOs::semGive,
            .semGiveFromIsr        = &FakeOs::semGiveFromIsr,
            .mutexCreate           = &FakeOs::mutexCreate,
            .mutexLock             = &FakeOs::mutexLock,
            .mutexUnlock           = &FakeOs::mutexUnlock,
            .queueCreate           = nullptr,
            .queueSend             = nullptr,
            .queueReceive          = nullptr,
            .taskCreate            = nullptr,
            .taskCurrent           = nullptr,
            .taskNotifyTake        = nullptr,
            .taskNotifyGive        = nullptr,
            .taskNotifyGiveFromIsr = &FakeOs::notifyTaskFromIsr,
            .getHeapStats          = nullptr,
            .getTaskStackHwm       = nullptr,
        };
        return embrOs_t{.pOps = &kOps, .pCtx = this};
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
    bool     bStarted = false;
    uint16_t count    = 0U;

    static bool start(
        void *pCtx
    )
    {
        static_cast<FakeQuadTimer *>(pCtx)->bStarted = true;
        return true;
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
    bool                 bRxIrqEnabled = false;
    bool                 bTxIrqEnabled = false;
    std::vector<uint8_t> blockingTx;
    std::vector<uint8_t> isrTx;

    static bool enableRxIrq(
        void *pCtx
    )
    {
        static_cast<FakeUart *>(pCtx)->bRxIrqEnabled = true;
        return true;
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
    bool                   bPresent = true;
    bool                   bStarted = false;
    uint8_t                address  = 0U;
    uint32_t               uid[3]   = {0x11223344U, 0x55667788U, 0x99AABBCCU};
    std::vector<uint8_t>   openedEps;
    std::vector<uint8_t>   flushedEps;
    std::vector<uint8_t>   stalledEps;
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
        static_cast<FakeUsbPcd *>(pCtx)->bStarted = true;
        return true;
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
        (void)pCtx;
        (void)ep;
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
        (void)pCtx;
        (void)ep;
    }

    static bool epTransmit(
        void          *pCtx,
        uint8_t        ep,
        const uint8_t *pBuf,
        uint32_t       len
    )
    {
        auto                *pSelf = static_cast<FakeUsbPcd *>(pCtx);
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
