#include "VirtualLight.h"

#include <gtest/gtest.h>

class CVirtualLightTest : public testing::Test
{
protected:
    CVirtualLight m_light;
};

TEST_F(CVirtualLightTest, shouldBeOffAtFirst)
{
    EXPECT_FALSE(m_light.IsOn());
}

TEST_F(CVirtualLightTest, shouldBeOnAfterItIsTurnedOn)
{
    EXPECT_TRUE(m_light.TurnOn().has_value());

    EXPECT_TRUE(m_light.IsOn());
}

TEST_F(CVirtualLightTest, shouldBeOffAfterItIsTurnedOff)
{
    ASSERT_TRUE(m_light.TurnOn().has_value());

    EXPECT_TRUE(m_light.TurnOff().has_value());

    EXPECT_FALSE(m_light.IsOn());
}

TEST_F(CVirtualLightTest, shouldStayOnWhenItIsTurnedOnAgain)
{
    ASSERT_TRUE(m_light.TurnOn().has_value());

    EXPECT_TRUE(m_light.TurnOn().has_value());

    EXPECT_TRUE(m_light.IsOn());
}

TEST_F(CVirtualLightTest, shouldStayOffWhenItIsTurnedOffAgain)
{
    ASSERT_TRUE(m_light.TurnOn().has_value());
    ASSERT_TRUE(m_light.TurnOff().has_value());

    EXPECT_TRUE(m_light.TurnOff().has_value());

    EXPECT_FALSE(m_light.IsOn());
}

TEST_F(CVirtualLightTest, shouldStayOffWhenItIsTurnedOffBeforeItWasEverOn)
{
    EXPECT_TRUE(m_light.TurnOff().has_value());

    EXPECT_FALSE(m_light.IsOn());
}
