#include "GAQtSpatialJogInput.h"
#ifdef GA_APP_SPATIAL_PREVIEW
#include <QEvent>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <algorithm>
#include <cmath>
#include <limits>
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
    connect(&timer_, &QTimer::timeout, this,
            [this]
            {
                count(statistics_.timerTicks);
                advance();
            });
}
bool GAQtSpatialJogInput::enable(double step)
{
    if (!std::isfinite(step) || step <= 0)
        return false;
    clearKeys();
    statistics_ = {};
    recorded_ = true;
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
void GAQtSpatialJogInput::count(qint64& value)
{
    if (value == std::numeric_limits<qint64>::max())
        statistics_.saturated = true;
    else
        ++value;
}
QByteArray GAQtSpatialJogInput::reportJson() const
{
    constexpr int SchemaVersion = 1;
    const auto& s = statistics_;
    const QJsonObject counters{{"motion_press_events", s.presses},
                               {"motion_release_events", s.releases},
                               {"ignored_auto_repeat_events", s.ignoredAutoRepeats},
                               {"timer_ticks", s.timerTicks},
                               {"advance_attempts", s.advances},
                               {"busy_advances", s.busyAdvances},
                               {"accepted_steps", s.acceptedSteps},
                               {"rejected_steps", s.rejectedSteps},
                               {"focus_resets", s.focusResets},
                               {"modifier_resets", s.modifierResets}};
    return QJsonDocument(QJsonObject{{"schema_version", SchemaVersion},
                                     {"kind", "keyboard_input_counters"},
                                     {"has_recording", recorded_},
                                     {"enabled", enabled_},
                                     {"step", step_},
                                     {"interval_ms", timer_.interval()},
                                     {"held_keys", int(std::count(held_.begin(), held_.end(), true))},
                                     {"counter_saturated", s.saturated},
                                     {"counters", counters},
                                     {"event_queue_ms", QJsonValue::Null},
                                     {"input_to_photon_ms", QJsonValue::Null},
                                     {"semantics",
                                      "Latest successful enable; accepted means submitted, not completed or rendered. "
                                      "Busy advances do not queue motion. Physical keyboard latency is not measured."}})
        .toJson();
}
void GAQtSpatialJogInput::clearKeys()
{
    held_.fill(false);
    timer_.stop();
}
void GAQtSpatialJogInput::advance()
{
    if (!enabled_)
        return;
    count(statistics_.advances);
    if (!ready_())
    {
        count(statistics_.busyAdvances);
        return;
    }
    const ga::coordinates::Vector3 offset{step_ * (int(held_[Right]) - int(held_[Left])),
                                          step_ * (int(held_[Forward]) - int(held_[Backward])),
                                          step_ * (int(held_[Up]) - int(held_[Down]))};
    if (offset.x != 0 || offset.y != 0 || offset.z != 0)
    {
        if (submit_(offset))
            count(statistics_.acceptedSteps);
        else
        {
            count(statistics_.rejectedSteps);
            disable();
        }
    }
}
bool GAQtSpatialJogInput::eventFilter(QObject* watched, QEvent* event)
{
    switch (event->type())
    {
    case QEvent::WindowDeactivate:
    case QEvent::FocusOut:
    case QEvent::Hide:
        if (enabled_ && std::any_of(held_.begin(), held_.end(),
                                    [](bool held)
                                    {
                                        return held;
                                    }))
            count(statistics_.focusResets);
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
            count(statistics_.modifierResets);
            clearKeys();
            return false;
        }
        const auto found = std::find(MotionKeys.begin(), MotionKeys.end(), key->key());
        if (found == MotionKeys.end())
            break;
        count(event->type() == QEvent::KeyPress ? statistics_.presses : statistics_.releases);
        if (key->isAutoRepeat())
        {
            count(statistics_.ignoredAutoRepeats);
            return true;
        }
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
