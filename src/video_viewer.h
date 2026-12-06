#pragma once
#include "core.h"
#include <QElapsedTimer>
#include <QTimer>
#include <mpv/client.h>

class QSlider;
class QLabel;
class QPushButton;
class QComboBox;
class QFrame;

class VideoViewer final : public DocumentViewer {
    Q_OBJECT
public:
    VideoViewer(QString path, StateStore *state, QWidget *parent = nullptr);
    ~VideoViewer() override;
    bool save() override;
    void shutdown() override;
    void setPlaybackSpeed(double speed);
    double playbackSpeed() const;
    void setVolume(double volume);
    double volume() const;
    void seek(double seconds);
    void setPaused(bool paused);
    bool paused() const;
    double position() const;
    double duration() const;
    int decodedWidth() const;
    bool pitchCorrection() const;
    QString lastError() const;
private:
    void pollMpv();
    void persist();
    void togglePause();
    bool setDouble(const char *name, double value);
    void report(const QString &operation, int error);
    mpv_handle *mpv_ = nullptr;
    QFrame *video_;
    QSlider *seek_;
    QSlider *volume_;
    QLabel *time_;
    QPushButton *play_;
    QComboBox *speed_;
    QTimer timer_;
    QElapsedTimer checkpoint_;
    QString error_;
    double duration_ = 0.;
    double position_ = 0.;
    double resume_ = 0.;
    double speedValue_ = 1.;
    double volumeValue_ = 80.;
    bool paused_ = false;
    bool seeking_ = false;
    bool shuttingDown_ = false;
    bool loaded_ = false;
};
