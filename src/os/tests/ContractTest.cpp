/**
 * @file ContractTest.cpp
 * @brief The contract of `embr/os/os.h` (`src/os/contract/`) on the host's kernel.
 */

/* ==== Application Includes ================================================ */
#include "contract/contract.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/host.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <cstddef>
#include <string>
#include <thread>
#include <vector>

/* ==== What the Contract Asks For ========================================== */

void
embrOsContractFail
(
    const char *pFile,
    int         line,
    const char *pWhat
)
{
    ADD_FAILURE_AT(pFile, line) << pWhat;
}

std::uint64_t
embrOsContractNowUs()
{
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(now).count()
    );
}

void
embrOsContractUntilWaiting
(
    std::uint32_t count
)
{
    const auto end =
        std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (embrOsHostWaiting() < count &&
           std::chrono::steady_clock::now() < end)
    {
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
}

void
embrOsContractInterrupt
(
    void (*fn)(void *),
    void *pCtx
)
{
    embrOsHostInterruptBegin();
    fn(pCtx);
    embrOsHostInterruptEnd();
}

namespace
{

std::vector<embrOsContractCase_t>
allCases()
{
    std::vector<embrOsContractCase_t> all;
    for (const auto part : {
             &embrOsContractTimeCases,
             &embrOsContractTaskCases,
             &embrOsContractMutexCases,
             &embrOsContractObjectCases,
             &embrOsContractLaterCases,
         })
    {
        std::size_t                 count  = 0U;
        const embrOsContractCase_t *pCases = part(&count);
        for (std::size_t i = 0U; i < count; ++i)
        {
            if (!pCases[i].bOneCore)
            {
                all.push_back(pCases[i]);
            }
        }
    }
    return all;
}

class OsContractTest : public ::testing::TestWithParam<embrOsContractCase_t>
{
};

} // namespace

TEST_P(
    OsContractTest,
    Holds
)
{
    GetParam().run();
}

INSTANTIATE_TEST_SUITE_P(
    Host,
    OsContractTest,
    ::testing::ValuesIn(allCases()),
    [](const auto &test) { return std::string(test.param.pName); }
);
