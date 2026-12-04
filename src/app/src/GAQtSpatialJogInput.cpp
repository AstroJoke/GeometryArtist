#include "GAQtSpatialJogInput.h"
#ifdef GA_APP_SPATIAL_PREVIEW
#include <QEvent>
#include <QKeyEvent>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace
{
constexpr auto MotionKeys = std::to_array<int>({Qt::Key_W, Qt::Key_A, Qt::Key_S, Qt::Key_D, Qt::Key_Q, Qt::Key_E});
}
GAQtSpatialJogInput::GAQtSpatialJogInput(QObject* owner, QObject* viewport, QObject* native,
                                         std::function<bool()> ready,
                                         std::function<bool(ga::coordinates::Vector3)> submit, int intervalMs)
    : QObject(owner)
    , viewport_(viewport)
    , native_(native)
    , ready_(std::move(ready))
    , submit_(std::move(submit))
{
    if (intervalMs <= 0)
        throw std::invalid_argument("Keyboard repeat interval must be positive");
    owner->installEventFilter(this);
    viewport->installEventFilter(this);
    native->installEventFilter(this);
    timer_.setInterval(intervalMs);
    connect(&timer_, &QTimer::timeout, this, &GAQtSpatialJogInput::advance);
}
bool GAQtSpatialJogInput::enable(double step)
{
    if (!std::isfinite(step) || step <= 0)
        return false;
    clearKeys();
    step_ = step;
    enabled_ = true;
    return true;
}
void GAQtSpatialJogInput::disable()
{
    enabled_ = false;
    clearKeys();
}
bool GAQtSpatialJogInput::enabled() const noexcept
{
    return enabled_;
}
void GAQtSpatialJogInput::clearKeys()
{
    held_.fill(false);
    timer_.stop();
}
void GAQtSpatialJogInput::advance()
{
    if (!enabled_ || !ready_())
        return;
    const ga::coordinates::Vector3 offset{step_ * (int(held_[Right]) - int(held_[Left])),
                                          step_ * (int(held_[Forward]) - int(held_[Backward])),
                                          step_ * (int(held_[Up]) - int(held_[Down]))};
    if ((offset.x != 0 || offset.y != 0 || offset.z != 0) && !submit_(offset))
        disable();
}
bool GAQtSpatialJogInput::eventFilter(QObject* watched, QEvent* event)
{
    switch (event->type())
    {
    case QEvent::WindowDeactivate:
    case QEvent::FocusOut:
    case QEvent::Hide:
        clearKeys();
        break;
    case QEvent::KeyPress:
    case QEvent::KeyRelease:
    {
        if (!enabled_ || (watched != viewport_ && watched != native_))
            break;
        const auto* key = static_cast<QKeyEvent*>(event);
        if (event->type() == QEvent::KeyPress && key->modifiers() != Qt::NoModifier)
        {
            clearKeys();
            return false;
        }
        const auto found = std::find(MotionKeys.begin(), MotionKeys.end(), key->key());
        if (found == MotionKeys.end())
            break;
        if (key->isAutoRepeat())
            return true;
        const auto index = static_cast<std::size_t>(found - MotionKeys.begin());
        if (event->type() == QEvent::KeyRelease)
            held_[index] = false;
        else
        {
            const bool alreadyHeld = held_[index];
            held_[index] = true;
            if (!alreadyHeld)
                advance();
        }
        if (enabled_ && std::any_of(held_.begin(), held_.end(),
                                    [](bool value)
                                    {
                                        return value;
                                    }))
            timer_.start();
        else
            timer_.stop();
        return true;
    }
    default:
        break;
    }
    return QObject::eventFilter(watched, event);
}
#endif
