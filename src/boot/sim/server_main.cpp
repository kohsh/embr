/**
 * @file server_main.cpp
 * @brief embr_boot_sim_server: serves one simulated board's bootloader over TCP.
 *
 * Prints `port=<n>` once it listens on 127.0.0.1, then serves until its
 * standard input closes. The board starts with empty flash, so it stays in
 * the bootloader; `--key` gives it the public key of a seed file (the hex
 * seed `embr_boot_tool keygen` writes) in key slot 0.
 */

/* ==== Library Includes ==================================================== */
#include <CLI/CLI.hpp>
#include <embr/boot/sim/SimDevice.h>
#include <embr/boot/sim/TcpSimServer.h>
#include <embr/boot/update/PackageBuilder.h>

/* ==== Standard Library Includes =========================================== */
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace
{

std::string
readText
(
    const std::string &path
)
{
    std::ifstream file(path);
    if (!file)
    {
        throw std::runtime_error("cannot read " + path);
    }
    return {std::istreambuf_iterator<char>(file),
            std::istreambuf_iterator<char>()};
}

} // namespace

int
main
(
    int    argc,
    char **argv
)
{
    CLI::App cli{"Serves a simulated Embr Boot board over TCP until standard "
                 "input closes"};
    std::string keyPath;
    uint32_t    seed = 1;
    cli.add_option(
        "--key", keyPath, "A seed file: its public key goes in key slot 0"
    );
    cli.add_option("--seed", seed, "The simulation's random seed");
    CLI11_PARSE(cli, argc, argv);

    try
    {
        embr::boot::sim::SimDevice::Options options;
        options.seed = seed;
        if (!keyPath.empty())
        {
            options.keys.emplace_back(
                0,
                embr::boot::SigningKey::fromSeedHex(readText(keyPath)).publicKey
            );
        }
        embr::boot::sim::SimDevice device(options);
        device.powerOn();
        const embr::boot::sim::TcpSimServer server(device);
        std::cout << "port=" << server.port() << std::endl;

        std::string line;
        while (std::getline(std::cin, line))
        {
        }
        return 0;
    }
    catch (const std::exception &e)
    {
        std::cerr << "embr_boot_sim_server: " << e.what() << "\n";
        return 1;
    }
}
