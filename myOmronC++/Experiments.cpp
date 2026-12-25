#include "BasicCamera.h"

void FreeRunPlainExperiment()
{
    int numImages = 100;
    CStApiAutoInit objStApiAutoInit; // Initialize StApi
    CIStSystemPtr pSystem(CreateIStSystem());

    BasicCamera camera(HOME_PC_DIRECTORY);

    if (camera.Initialize(pSystem))
    {
        camera.StartAcquisition(numImages);
        camera.FreeRunCapture0();
        camera.StopAcquisition();
    }
}

/* Experiment that runs frame acquisition -> image saving -> OpenCV Mat conversion in series
and measures the time each stage takes */
void FreeRunExperiment()
{
    int numImages = 100;
    CStApiAutoInit objStApiAutoInit; // Initialize StApi
    CIStSystemPtr pSystem(CreateIStSystem());

    BasicCamera camera(HOME_PC_DIRECTORY);

    if (camera.Initialize(pSystem))
    {
        camera.StartAcquisition(numImages);
        camera.FreeRunCapture1();

        camera.StopAcquisition();
    }
}