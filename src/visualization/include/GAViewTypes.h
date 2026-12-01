#pragma once

#include <cstdint>

enum class GAViewStatus : std::uint8_t
{
    Success,
    NotInitialized,
    InvalidArgument,
    Unsupported,
    Failed
};

/**
 * @brief Logical viewport size and the platform pixel-density scale.
 *
 * devicePixelRatio converts logical UI units to physical framebuffer pixels.
 */
struct GAViewportExtent
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    float devicePixelRatio = 1.0F;
};

enum class GAViewCommandType : std::uint8_t
{
    Orbit,
    Pan,
    Zoom,
    FitAll,
    Select,
    ClearSelection,
    SetCamera
};

/**
 * @brief Backend-independent user-intent command for camera or selection control.
 */
struct GAViewCommand
{
    GAViewCommandType type = GAViewCommandType::FitAll;
    double x = 0.0;
    double y = 0.0;
    double value = 0.0;
};
