/**
 * @file FuzzReplayMain.cpp
 * @brief Corpus replay driver for normal host builds without libFuzzer.
 */

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *pData, size_t size);

namespace
{

bool
readFileBytes
(
    const std::filesystem::path &path,
    std::vector<uint8_t>        &out
)
{
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in)
    {
        return false;
    }
    const auto endPos = in.tellg();
    if (endPos < 0)
    {
        return false;
    }
    out.resize(static_cast<size_t>(endPos));
    if (!out.empty())
    {
        in.seekg(0, std::ios::beg);
        if (!in.read(
                reinterpret_cast<char *>(out.data()),
                static_cast<std::streamsize>(out.size())
            ))
        {
            return false;
        }
    }
    return true;
}

} // namespace

int
main
(
    int   argc,
    char *argv[]
)
{
    if (argc < 2)
    {
        std::cerr << "Usage: " << ((argc > 0) ? argv[0] : "fuzz_replay")
                  << " <corpus-dir>...\n";
        return 2;
    }

    size_t totalFiles = 0U;
    for (int argIdx = 1; argIdx < argc; ++argIdx)
    {
        const std::filesystem::path corpusDir(argv[argIdx]);
        std::error_code             ec;
        if (!std::filesystem::exists(corpusDir, ec) ||
            !std::filesystem::is_directory(corpusDir, ec))
        {
            std::cerr << "Missing corpus directory: " << corpusDir << '\n';
            return 1;
        }

        std::vector<std::filesystem::path> files;
        for (const auto &entry :
             std::filesystem::directory_iterator(corpusDir, ec))
        {
            if (ec)
            {
                std::cerr << "Error reading corpus directory " << corpusDir
                          << ": " << ec.message() << '\n';
                return 1;
            }
            if (!entry.is_regular_file(ec))
            {
                continue;
            }
            const std::string filename = entry.path().filename().string();
            if (filename.starts_with('.'))
            {
                continue;
            }
            files.push_back(entry.path());
        }
        std::sort(files.begin(), files.end());

        for (const auto &file : files)
        {
            std::vector<uint8_t> bytes;
            if (!readFileBytes(file, bytes))
            {
                std::cerr << "Failed to read seed file: " << file << '\n';
                return 1;
            }
            static const uint8_t kEmpty = 0U;
            const uint8_t       *pData = bytes.empty() ? &kEmpty : bytes.data();
            (void)LLVMFuzzerTestOneInput(pData, bytes.size());
            ++totalFiles;
        }
    }

    if (totalFiles == 0U)
    {
        std::cerr << "No corpus seed files found.\n";
        return 1;
    }

    std::cout << "Replayed " << totalFiles << " seed file(s).\n";
    return 0;
}
