#pragma once

#include <cstdint>
#include <optional>

namespace net
{

/**
 * @brief Read how fast the cable of a network adapter of this computer can carry data, without sending anything to the network.
 * @param hostAddress IPv4 address of the adapter as a number, whose highest byte is the first one of the address
 * @return Speed in bits per second, or nothing when no adapter has this address or macOS does not know the speed
 */
[[nodiscard]] std::optional<uint64_t> ReadLinkSpeed(uint32_t hostAddress);

} // namespace net
