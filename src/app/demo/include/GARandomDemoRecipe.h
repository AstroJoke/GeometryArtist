#pragma once
#include "GARandomDemoSettings.h"
#include "GASpatialPreviewSession.h"

struct GARandomDemoRecipe
{
    GARandomDemoSettings settings;
    std::shared_ptr<const GADataObject> stock, operand;
    GASpatialPreviewMotion motion;
};

GARandomDemoRecipe gaRandomDemoRecipe(GARandomDemoSettings settings = {});
