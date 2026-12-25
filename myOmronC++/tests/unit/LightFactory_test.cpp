#include "LightFactory.h"

#include <memory>
#include <string>

#include <gtest/gtest.h>

#include "ILightController.h"

/**
 * @brief Light controller that touches no serial port, for exercising the factory.
 */
class FakeLightController final : public ILightController
{
public:
    bool open(const std::string& /*port*/, unsigned long /*baud*/) override
    {
        m_isOpen = true;
        return true;
    }

    void close() override
    {
        m_isOpen = false;
    }

    bool isOpen() const override
    {
        return m_isOpen;
    }

    bool setBrightness(char /*channel*/, int /*value*/) override
    {
        return true;
    }

    bool trigger_ms(char /*channel*/, double /*ms*/) override
    {
        return true;
    }

private:
    bool m_isOpen{false};
};

static std::shared_ptr<ILightController> createFakeController(bool /*lowercaseOption*/)
{
    return std::make_shared<FakeLightController>();
}

/**
 * @brief Registers a fake model before each test and removes it afterwards.
 *
 * LightFactory is a process-wide singleton, so a model left registered would
 * leak into the next test.
 */
class LightFactoryTest : public testing::Test
{
protected:
    void SetUp() override
    {
        LightFactory::instance().registerModel(MODEL_NAME, createFakeController);
    }

    void TearDown() override
    {
        LightFactory::instance().unregisterModel(MODEL_NAME);
    }

    static constexpr const char* MODEL_NAME = "FakeModel";
};

TEST_F(LightFactoryTest, shouldCreateControllerForRegisteredModel)
{
    const std::shared_ptr<ILightController> pController = LightFactory::instance().create(MODEL_NAME);

    EXPECT_NE(pController, nullptr);
}

TEST_F(LightFactoryTest, shouldReturnNullForUnknownModel)
{
    const std::shared_ptr<ILightController> pController = LightFactory::instance().create("NoSuchModel");

    EXPECT_EQ(pController, nullptr);
}

TEST_F(LightFactoryTest, shouldRejectDuplicateModelName)
{
    const bool isRegistered = LightFactory::instance().registerModel(MODEL_NAME, createFakeController);

    EXPECT_FALSE(isRegistered);
}
