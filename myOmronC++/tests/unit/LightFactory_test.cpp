#include "LightFactory.h"

#include <memory>
#include <string>

#include <gtest/gtest.h>

#include "ILightController.h"

/**
 * @brief Light controller that touches no serial port, for exercising the factory.
 */
class CFakeLightController final : public ILightController
{
public:
    bool Open(const std::string& /*sPort*/, unsigned long /*ulBaud*/) override
    {
        m_bOpen = true;
        return true;
    }

    void Close() override
    {
        m_bOpen = false;
    }

    bool IsOpen() const override
    {
        return m_bOpen;
    }

    bool SetBrightness(char /*cChannel*/, int /*iValue*/) override
    {
        return true;
    }

    bool TriggerMs(char /*cChannel*/, double /*ms*/) override
    {
        return true;
    }

private:
    bool m_bOpen{false};
};

static std::shared_ptr<ILightController> CreateFakeController(bool /*bLowercaseOption*/)
{
    return std::make_shared<CFakeLightController>();
}

/**
 * @brief Fixture that registers a fake model for each test. It unregisters the model afterwards because CLightFactory is a process-wide singleton.
 */
class CLightFactoryTest : public testing::Test
{
protected:
    void SetUp() override
    {
        CLightFactory::GetInstance().RegisterModel(MODEL_NAME, CreateFakeController);
    }

    void TearDown() override
    {
        CLightFactory::GetInstance().UnregisterModel(MODEL_NAME);
    }

    static constexpr const char* MODEL_NAME = "FakeModel";
};

TEST_F(CLightFactoryTest, shouldCreateControllerForRegisteredModel)
{
    const std::shared_ptr<ILightController> pController = CLightFactory::GetInstance().Create(MODEL_NAME);

    EXPECT_NE(pController, nullptr);
}

TEST_F(CLightFactoryTest, shouldReturnNullForUnknownModel)
{
    const std::shared_ptr<ILightController> pController = CLightFactory::GetInstance().Create("NoSuchModel");

    EXPECT_EQ(pController, nullptr);
}

TEST_F(CLightFactoryTest, shouldRejectDuplicateModelName)
{
    const bool bRegistered = CLightFactory::GetInstance().RegisterModel(MODEL_NAME, CreateFakeController);

    EXPECT_FALSE(bRegistered);
}
