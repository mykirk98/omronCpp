#include <QGuiApplication>
#include <QtEnvironmentVariables>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

TEST(ScreenTestMainTest, shouldRunWithoutAScreen)
{
    ASSERT_NE(qGuiApp, nullptr);
    EXPECT_EQ(QGuiApplication::platformName().toStdString(), "offscreen");
}

int main(int argc, char* argv[])
{
    // Set here and not in CMake, so that no window opens when this program is started by hand either.
    qputenv("QT_QPA_PLATFORM", "offscreen");
    const QGuiApplication app{argc, argv};

    testing::InitGoogleMock(&argc, argv);
    return RUN_ALL_TESTS();
}
