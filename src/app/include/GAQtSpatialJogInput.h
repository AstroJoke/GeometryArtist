#pragma once
#ifdef GA_APP_SPATIAL_PREVIEW
#include "GACoordinateFrames.h"

#include <QObject>
#include <QTimer>
#include <array>
#include <functional>

// Track held keys and submit motion when the preview is ready.
class GAQtSpatialJogInput : public QObject
{
public:
    static constexpr int DefaultIntervalMs = 40;
    GAQtSpatialJogInput(QObject* owner, QObject* viewport, QObject* native, std::function<bool()> ready,
                        std::function<bool(ga::coordinates::Vector3)> submit, int intervalMs = DefaultIntervalMs);
    bool enable(double step);
    void disable();
    bool enabled() const noexcept;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void clearKeys();
    void advance();
    QObject* viewport_;
    QObject* native_;
    std::function<bool()> ready_;
    std::function<bool(ga::coordinates::Vector3)> submit_;
    QTimer timer_;
    enum MotionKey : std::size_t
    {
        Forward,
        Left,
        Backward,
        Right,
        Up,
        Down,
        Count
    };
    std::array<bool, Count> held_{};
    double step_ = 0;
    bool enabled_ = false;
};
#endif
