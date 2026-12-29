#include "SampleSettings.h"

#include "Mode.h"
#include "Workspace.h"

CSensitivity MakeSensitivity(int iLevel)
{
    return CSensitivity::FromLevel(iLevel).value();
}

Settings MakeUsedSettings()
{
    return Settings{.mode = Mode::Live, .datasetFolder = "/images/metal_nut", .cameraSerial = "SERIAL_A", .sensitivity = MakeSensitivity(8), .workspace = Workspace::Camera};
}

testing::Matcher<const Settings&> Equals(const Settings& expected)
{
    // A new value in `Settings` breaks the build here until it is compared too.
    return testing::FieldsAre(expected.mode, expected.datasetFolder, expected.cameraSerial, expected.sensitivity, expected.workspace);
}
