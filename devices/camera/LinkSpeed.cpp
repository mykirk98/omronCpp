#include "LinkSpeed.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <vector>

#include <ifaddrs.h>
#include <net/if.h>
#include <net/route.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/sysctl.h>

/**
 * @brief Find the network adapter that has an address.
 * @param hostAddress IPv4 address as a number
 * @return Number that macOS gave the adapter, or 0 when no adapter has the address
 */
static unsigned int GetAdapterIndex(uint32_t hostAddress)
{
    ifaddrs* pFirst = nullptr;
    if (getifaddrs(&pFirst) != 0)
    {
        return 0;
    }

    const std::unique_ptr<ifaddrs, decltype(&freeifaddrs)> pEntries{pFirst, &freeifaddrs};
    for (const ifaddrs* pEntry = pFirst; pEntry != nullptr; pEntry = pEntry->ifa_next)
    {
        const sockaddr* pAddress = pEntry->ifa_addr;
        if (pAddress != nullptr && pAddress->sa_family == AF_INET && ntohl(reinterpret_cast<const sockaddr_in*>(pAddress)->sin_addr.s_addr) == hostAddress)
        {
            return if_nametoindex(pEntry->ifa_name);
        }
    }
    return 0;
}

/**
 * @brief Ask macOS for what it knows about a network adapter.
 * @param uIndex Number that macOS gave the adapter
 * @return Messages of different kinds, one directly after the other, or none when macOS does not answer
 */
static std::vector<std::byte> ReadAdapterMessages(unsigned int uIndex)
{
    std::array<int, 6> query{CTL_NET, PF_ROUTE, 0, 0, NET_RT_IFLIST2, static_cast<int>(uIndex)};
    size_t size = 0;
    if (sysctl(query.data(), query.size(), nullptr, &size, nullptr, 0) != 0)
    {
        return {};
    }

    std::vector<std::byte> messages(size);
    if (sysctl(query.data(), query.size(), messages.data(), &size, nullptr, 0) != 0)
    {
        return {};
    }
    messages.resize(size);
    return messages;
}

std::optional<uint64_t> net::ReadLinkSpeed(uint32_t hostAddress)
{
    const unsigned int uIndex = GetAdapterIndex(hostAddress);
    // 0 would ask for all adapters.
    if (uIndex == 0)
    {
        return std::nullopt;
    }

    // The message about the adapter itself comes first, and those about its addresses follow.
    const std::vector<std::byte> messages = ReadAdapterMessages(uIndex);
    if_msghdr2 adapter{};
    if (messages.size() < sizeof(adapter))
    {
        return std::nullopt;
    }
    std::memcpy(&adapter, messages.data(), sizeof(adapter));
    if (adapter.ifm_type != RTM_IFINFO2 || adapter.ifm_data.ifi_baudrate == 0)
    {
        return std::nullopt;
    }
    return adapter.ifm_data.ifi_baudrate;
}
