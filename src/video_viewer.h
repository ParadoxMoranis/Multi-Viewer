#pragma once
#include "core.h"
#include <QTimer>
#include <mpv/client.h>

class QSlider;
class QLabel;
class QPushButton;
class QComboBox;
class QFrame;
class QBoxLayout;

class MpvGlSurface;
class VideoViewer final : public DocumentViewer {
    Q_OBJECT
public:
    enum class DecodeMode { AutoSafe, AutoCopy, Software };
    Q_ENUM(DecodeMode)
    VideoViewer(QString path, StateStore *state, QWidget *parent = nullptr);
    ~VideoViewer() override;
    bool save() override;
    void shutdown() override;
    void setPlaybackSpeed(double speed);
    double playbackSpeed() const;
    void setVolume(double volume);
    double volume() const;
    void setMuted(bool muted);
    bool muted() const;
    void setBrightness(double brightness);
    double brightness() const;
    void resetPlaybackSettings();
    void setDecodeMode(DecodeMode mode);
    DecodeMode decodeMode() const;
    QString activeHardwareDecoder() const;
    QString videoCodec() const;
    void seek(double seconds);
    void seekTo(double seconds);
    void setPaused(bool paused);
    bool paused() const;
    double position() const;
    double duration() const;
    int decodedWidth() const;
    int decodedHeight() const;
    bool pitchCorrection() const;
    QString lastError() const;
    int presentedFrames() const;
    void setFullscreen(bool fullscreen);
    bool fullscreen() const;
signals:
    void fullscreenRequested(bool fullscreen);
protected:
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
private:
    void pollMpv();
    void persist();
    void togglePause();
    void refreshControls();
    void refreshDecoderInfo();
    void showShortcutHelp();
    bool commandSeek(double seconds, const char *mode);
    bool setFlag(const char *name, bool value);
    QString stringProperty(const char *name) const;
    bool setDouble(const char *name, double value);
    void report(const QString &operation, int error);
    void reportMessage(const QString &message);
    void loadMedia();
    MpvGlSurface *glSurface_ = nullptr;
    mpv_handle *mpv_ = nullptr;
    QFrame *video_;
    QSlider *seek_;
    QSlider *volume_;
    QSlider *brightness_;
    QLabel *volumeLabel_;
    QLabel *brightnessLabel_;
    QLabel *decoderInfo_;
    QLabel *errorLabel_;
    QPushButton *mute_;
    QPushButton *fullscreenButton_;
    QLabel *time_;
    QPushButton *play_;
    QComboBox *speed_;
    QComboBox *decode_;
    QBoxLayout *playbackRow_;
    QBoxLayout *settingsRow_;
    QBoxLayout *playbackOptions_;
    QBoxLayout *imageControls_;
    QBoxLayout *transport_;
    QTimer timer_;
    QString error_;
    double duration_ = 0.;
    double position_ = 0.;
    double resume_ = 0.;
    double speedValue_ = 1.;
    double volumeValue_ = 80.;
    double brightnessValue_ = 0.;
    DecodeMode decodeMode_ = DecodeMode::AutoSafe;
    bool muted_ = false;
    bool fullscreen_ = false;
    bool paused_ = false;
    bool seeking_ = false;
    bool shuttingDown_ = false;
    bool loaded_ = false;
    int checkpointTicks_ = 0;
};
