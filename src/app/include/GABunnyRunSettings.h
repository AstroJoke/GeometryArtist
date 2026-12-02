#pragma once
struct GABunnyRunSettings
{
    unsigned detail = 0, partitionDepth = 3;
    bool threeAxes = true, cutDuringReorientation = true;
    double rotationStepDegrees = 5;
    bool quantizeInput = true;
};
