#pragma once
#include "GAMeshFrame.h"

#include <QColor>
#include <QMatrix4x4>
#include <algorithm>

namespace ga::render::qt
{
// Qt conversion belongs at host/backend boundaries, never in the shared data contract.
inline Matrix4f fromQt(const QMatrix4x4& value)
{
    Matrix4f result;
    std::copy_n(value.constData(), result.elements.size(), result.elements.begin());
    return result;
}
inline QMatrix4x4 toQt(const Matrix4f& value)
{
    QMatrix4x4 result;
    // The float-pointer constructor takes row-major input; data() is column-major.
    std::copy(value.elements.begin(), value.elements.end(), result.data());
    return result;
}
inline Color4f fromQt(const QColor& value)
{
    return {float(value.redF()), float(value.greenF()), float(value.blueF()), float(value.alphaF())};
}
inline QColor toQt(const Color4f& value)
{
    return QColor::fromRgbF(value.r, value.g, value.b, value.a);
}
} // namespace ga::render::qt
