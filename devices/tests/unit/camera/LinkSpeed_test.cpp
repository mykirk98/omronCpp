#include "LinkSpeed.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include <arpa/inet.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "FakeCamera.h"

using testing::Contains;
using testing::Field;

static std::optional<uint64_t> ReadLinkSpeedAt(const std::string& sAddress)
{
    return net::ReadLinkSpeed(ntohl(inet_addr(sAddress.c_str())));
}

TEST(LinkSpeedTest, shouldNotKnowSpeedOfAddressThatNoAdapterHas)
{
    // Reserved for documentation, so no computer has it.
    EXPECT_EQ(ReadLinkSpeedAt("192.0.2.1"), std::nullopt);
}

TEST(LinkSpeedTest, shouldNotTakeZeroForSpeed)
{
    // The adapter with which the computer reaches itself has no cable, and macOS gives 0 as its speed.
    ASSERT_THAT(GetOwnAddresses(), Contains(Field(&OwnAddress::sAddress, "127.0.0.1")));

    EXPECT_EQ(ReadLinkSpeedAt("127.0.0.1"), std::nullopt);
}

TEST(LinkSpeedTest, shouldReadSpeedOfEachAdapter)
{
    for (const OwnAddress& own : GetOwnAddresses())
    {
        SCOPED_TRACE(own.bitsPerSecond);
        const std::optional<uint64_t> bitsPerSecond = ReadLinkSpeedAt(own.sAddress);

        EXPECT_NE(bitsPerSecond, 0U);
        EXPECT_EQ(std::min<uint64_t>(bitsPerSecond.value_or(0), std::numeric_limits<uint32_t>::max()), own.bitsPerSecond);
    }
}
