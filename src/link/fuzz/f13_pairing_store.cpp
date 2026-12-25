/**
 * @file f13_pairing_store.cpp
 * @brief F-13 fuzzer: PairingStore state machine against a reference model with
 *        a fake clock.
 */

/* ==== Library Includes ==================================================== */
#include <embr/link/pairing/PairingStore.h>
#include <fuzzer/FuzzedDataProvider.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <ranges>
#include <string>
#include <vector>

namespace
{

using embr::link::AccessToken;
using embr::link::PairedDevice;
using embr::link::PairingCode;
using embr::link::PairingStore;

using TimePoint = std::chrono::system_clock::time_point;

struct ModelCode
{
    uint32_t  code = 0U;
    TimePoint expiresAt;
    uint32_t  attempts = 0U;
};

struct ModelDevice
{
    std::string id;
    AccessToken token{};
    TimePoint   pairedAt;
    TimePoint   lastSeen;
};

class ModelStore
{
  public:
    explicit ModelStore(
        TimePoint start
    )
    : m_now(start)
    {
    }

    void advance(
        std::chrono::seconds delta
    )
    {
        m_now += delta;
    }

    [[nodiscard]] TimePoint now() const
    {
        return m_now;
    }

    void onBegin(
        const PairingCode &c
    )
    {
        m_code = ModelCode{
            .code      = c.code,
            .expiresAt = m_now + PairingStore::kCodeLifetime,
            .attempts  = 0U,
        };
    }

    void onCancel()
    {
        m_code.reset();
    }

    [[nodiscard]] bool expectsActiveCode() const
    {
        return m_code.has_value() && (m_now < m_code->expiresAt);
    }

    [[nodiscard]] bool expectsPairSuccess(
        uint32_t guess
    ) const
    {
        return m_code.has_value() && (m_now < m_code->expiresAt) &&
               (m_code->code == guess);
    }

    void recordPairFail()
    {
        if (m_code.has_value() && (m_now < m_code->expiresAt) &&
            (++m_code->attempts >= PairingStore::kMaxCodeAttempts))
        {
            m_code.reset();
        }
    }

    void addDevice(
        std::string        id,
        const AccessToken &token
    )
    {
        if (m_devices.size() >= PairingStore::kMaxDevices)
        {
            const auto oldest = std::ranges::min_element(
                m_devices, {}, [](const ModelDevice &d) { return d.lastSeen; }
            );
            m_retiredTokens.push_back(oldest->token);
            m_devices.erase(oldest);
        }
        m_devices.push_back(
            {
                .id       = std::move(id),
                .token    = token,
                .pairedAt = m_now,
                .lastSeen = m_now,
            }
        );
    }

    void onPairSuccess(
        const std::string &id,
        const AccessToken &token
    )
    {
        m_code.reset();
        addDevice(id, token);
    }

    [[nodiscard]] std::optional<std::string> authenticate(
        const AccessToken &token
    )
    {
        std::optional<std::string> foundId;
        for (auto &d : m_devices)
        {
            if (d.token == token)
            {
                d.lastSeen = m_now;
                foundId    = d.id;
            }
        }
        return foundId;
    }

    bool revoke(
        const std::string &id
    )
    {
        for (auto it = m_devices.begin(); it != m_devices.end(); ++it)
        {
            if (it->id == id)
            {
                m_retiredTokens.push_back(it->token);
                m_devices.erase(it);
                return true;
            }
        }
        return false;
    }

    void revokeAll()
    {
        for (const auto &d : m_devices)
        {
            m_retiredTokens.push_back(d.token);
        }
        m_devices.clear();
    }

    void verifyDevices(
        const std::vector<PairedDevice> &actual
    ) const
    {
        if ((actual.size() > PairingStore::kMaxDevices) ||
            (actual.size() != m_devices.size()))
        {
            std::abort();
        }
        std::vector<ModelDevice> sorted = m_devices;
        std::ranges::stable_sort(
            sorted, std::ranges::greater{}, &ModelDevice::pairedAt
        );
        for (size_t i = 0U; i < sorted.size(); ++i)
        {
            if ((actual[i].id != sorted[i].id) ||
                (actual[i].pairedAt != sorted[i].pairedAt) ||
                (actual[i].lastSeen != sorted[i].lastSeen))
            {
                std::abort();
            }
        }
    }

    [[nodiscard]] const std::vector<ModelDevice> &devices() const
    {
        return m_devices;
    }

    [[nodiscard]] const std::vector<AccessToken> &retiredTokens() const
    {
        return m_retiredTokens;
    }

    [[nodiscard]] std::optional<uint32_t> currentCode() const
    {
        return m_code ? std::optional<uint32_t>(m_code->code) : std::nullopt;
    }

  private:
    TimePoint                m_now;
    std::optional<ModelCode> m_code;
    std::vector<ModelDevice> m_devices;
    std::vector<AccessToken> m_retiredTokens;
};

void
opPair
(
    ModelStore              &model,
    PairingStore            &store,
    FuzzedDataProvider      &fdp,
    std::optional<uint32_t> &lastIssuedCode
)
{
    const auto guessMode = fdp.ConsumeIntegralInRange<uint8_t>(0U, 2U);
    auto       guess     = fdp.ConsumeIntegralInRange<uint32_t>(0U, 999999U);
    if ((guessMode == 0U) && lastIssuedCode.has_value())
    {
        guess = *lastIssuedCode;
    }
    else if ((guessMode == 1U) && lastIssuedCode.has_value())
    {
        guess = (*lastIssuedCode + 1U) % 1000000U;
    }
    const std::string name  = fdp.ConsumeRandomLengthString(24U);
    const bool        bWant = model.expectsPairSuccess(guess);
    const auto        res   = store.pair(guess, name);
    if (res.has_value() != bWant)
    {
        std::abort();
    }
    if (res.has_value())
    {
        model.onPairSuccess(res->device.id, res->token);
    }
    else
    {
        model.recordPairFail();
    }
}

void
opAuthenticate
(
    ModelStore         &model,
    PairingStore       &store,
    FuzzedDataProvider &fdp
)
{
    const auto  tokMode = fdp.ConsumeIntegralInRange<uint8_t>(0U, 2U);
    AccessToken tok{};
    if ((tokMode == 0U) && !model.devices().empty())
    {
        const auto idx =
            fdp.ConsumeIntegralInRange<size_t>(0U, model.devices().size() - 1U);
        tok = model.devices()[idx].token;
    }
    else if ((tokMode == 1U) && !model.retiredTokens().empty())
    {
        const auto idx = fdp.ConsumeIntegralInRange<size_t>(
            0U, model.retiredTokens().size() - 1U
        );
        tok = model.retiredTokens()[idx];
    }
    else
    {
        const auto bytes = fdp.ConsumeBytes<uint8_t>(tok.size());
        if (!bytes.empty())
        {
            std::memcpy(tok.data(), bytes.data(), bytes.size());
        }
    }
    const auto expectedId = model.authenticate(tok);
    const auto actual     = store.authenticate(tok);
    if (actual.has_value() != expectedId.has_value())
    {
        std::abort();
    }
    if (actual.has_value() && (actual->id != *expectedId))
    {
        std::abort();
    }
}

void
opRevoke
(
    ModelStore               &model,
    PairingStore             &store,
    FuzzedDataProvider       &fdp,
    std::vector<std::string> &retiredIds
)
{
    std::string id = "missing-id";
    if (!model.devices().empty() && fdp.ConsumeBool())
    {
        const auto idx =
            fdp.ConsumeIntegralInRange<size_t>(0U, model.devices().size() - 1U);
        id = model.devices()[idx].id;
    }
    else if (!retiredIds.empty() && fdp.ConsumeBool())
    {
        const auto idx =
            fdp.ConsumeIntegralInRange<size_t>(0U, retiredIds.size() - 1U);
        id = retiredIds[idx];
    }
    const bool bExpected = model.revoke(id);
    const bool bActual   = store.revoke(id);
    if (bActual != bExpected)
    {
        std::abort();
    }
    if (bActual)
    {
        retiredIds.push_back(id);
    }
}

void
runStoreOp
(
    ModelStore               &model,
    PairingStore             &store,
    FuzzedDataProvider       &fdp,
    std::optional<uint32_t>  &lastIssuedCode,
    std::vector<std::string> &retiredIds
)
{
    const auto op = fdp.ConsumeIntegralInRange<uint8_t>(0U, 7U);
    switch (op)
    {
        case 0U:
        {
            const auto secs = fdp.ConsumeIntegralInRange<int64_t>(0, 400);
            model.advance(std::chrono::seconds(secs));
            const auto active = store.activeCode();
            if (active.has_value() != model.expectsActiveCode())
            {
                std::abort();
            }
            if (active.has_value() && (active->code != model.currentCode()))
            {
                std::abort();
            }
            break;
        }
        case 1U:
        {
            const auto code = store.beginPairing();
            if (!code.has_value() || (code->code >= 1000000U))
            {
                std::abort();
            }
            lastIssuedCode = code->code;
            model.onBegin(*code);
            break;
        }
        case 2U:
            store.cancelPairing();
            model.onCancel();
            break;
        case 3U: opPair(model, store, fdp, lastIssuedCode); break;
        case 4U:
        {
            const std::string name = fdp.ConsumeRandomLengthString(24U);
            const auto        res  = store.approve(name);
            if (!res.has_value())
            {
                std::abort();
            }
            model.addDevice(res->device.id, res->token);
            break;
        }
        case 5U: opAuthenticate(model, store, fdp); break;
        case 6U: opRevoke(model, store, fdp, retiredIds); break;
        case 7U:
            store.revokeAll();
            for (const auto &d : model.devices())
            {
                retiredIds.push_back(d.id);
            }
            model.revokeAll();
            break;
        default: break;
    }
    model.verifyDevices(store.devices());
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput // NOLINT(readability-identifier-naming)
    (
        const uint8_t *pData,
        size_t         size
    )
{
    FuzzedDataProvider fdp(pData, size);

    const TimePoint kStart(std::chrono::seconds(1700000000));
    ModelStore      model(kStart);
    PairingStore store("embr-fuzz-f13", {}, [&model] { return model.now(); });

    std::optional<uint32_t>  lastIssuedCode;
    std::vector<std::string> retiredIds;

    const auto ops = fdp.ConsumeIntegralInRange<size_t>(1U, 90U);
    for (size_t i = 0U; (i < ops) && (fdp.remaining_bytes() > 0U); ++i)
    {
        runStoreOp(model, store, fdp, lastIssuedCode, retiredIds);
    }

    return 0;
}
