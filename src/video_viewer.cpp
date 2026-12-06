#include "video_viewer.h"
#include <QApplication>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>
#include <QFile>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace {
QString timestamp(double seconds) {
    const qint64 total = qMax<qint64>(0, static_cast<qint64>(seconds));
    return QStringLiteral("%1:%2:%3").arg(total / 3600, 2, 10, QLatin1Char('0'))
        .arg(total / 60 % 60, 2, 10, QLatin1Char('0')).arg(total % 60, 2, 10, QLatin1Char('0'));
}
}

VideoViewer::VideoViewer(QString path, StateStore *state, QWidget *parent)
    : DocumentViewer(std::move(path), state, parent), video_(new QFrame(this)),
      seek_(new QSlider(Qt::Horizontal, this)), volume_(new QSlider(Qt::Horizontal, this)),
      time_(new QLabel(this)), play_(new QPushButton(tr("暂停"), this)), speed_(new QComboBox(this)) {
    video_->setMinimumSize(320, 180);
    video_->setStyleSheet("background: #11151a");
    video_->setAttribute(Qt::WA_NativeWindow);
    seek_->setRange(0, 10000);
    volume_->setRange(0, 100);
    const QVariantMap saved = state->get("video:" + this->path(), QVariantMap{}).toMap();
    resume_ = qMax(0., saved.value("position", 0.).toDouble());
    speedValue_ = std::clamp(saved.value("speed", 1.).toDouble(), .5, 3.);
    volumeValue_ = std::clamp(saved.value("volume", state->get("video.volume", 80.)).toDouble(), 0., 100.);
    volume_->setValue(qRound(volumeValue_));
    for (double value : {.5, .75, 1., 1.25, 1.5, 1.75, 2., 2.5, 3.}) speed_->addItem(QString::number(value) + QStringLiteral("×"), value);
    speed_->setCurrentIndex(speed_->findData(speedValue_));
    auto *back = new QPushButton(tr("−5 秒"), this);
    auto *forward = new QPushButton(tr("+5 秒"), this);
    auto *controls = new QHBoxLayout;
    controls->addWidget(play_); controls->addWidget(back); controls->addWidget(forward);
    controls->addWidget(time_); controls->addStretch(); controls->addWidget(speed_);
    controls->addWidget(new QLabel(tr("音量"), this)); controls->addWidget(volume_);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(video_, 1); layout->addWidget(seek_); layout->addLayout(controls);

    mpv_ = mpv_create();
    if (!mpv_) throw std::runtime_error("mpv_create failed");
    try {
        auto option = [this](const char *name, const char *value) {
            const int rc = mpv_set_option_string(mpv_, name, value);
            if (rc < 0) throw std::runtime_error(QString("libmpv %1: %2").arg(name, mpv_error_string(rc)).toStdString());
        };
        const bool headless = QApplication::platformName() == "offscreen";
        if (!headless && QApplication::platformName() != "xcb") throw std::runtime_error("libmpv wid embedding requires Qt xcb/XWayland; launch with QT_QPA_PLATFORM=xcb");
        option("config", "no");
        option("load-scripts", "no");
        option("terminal", "no");
        option("audio-pitch-correction", "yes");
        option("keep-open", "yes");
        option("hwdec", headless ? "no" : "auto-safe");
        if (headless) { option("vo", "null"); option("ao", "null"); }
        else {
            const QByteArray wid = QByteArray::number(static_cast<qulonglong>(video_->winId()));
            option("wid", wid.constData());
            option("vo", "gpu-next");
        }
        const int initialized = mpv_initialize(mpv_);
        if (initialized < 0) throw std::runtime_error(mpv_error_string(initialized));
        const QByteArray filename = QFile::encodeName(this->path());
        const QByteArray start = QByteArray("start=") + QByteArray::number(resume_, 'f', 3);
        const char *args[] = {"loadfile", filename.constData(), "replace", "-1", start.constData(), nullptr};
        const int rc = mpv_command(mpv_, args);
        if (rc < 0) throw std::runtime_error(mpv_error_string(rc));
        setDouble("volume", volumeValue_);
        setDouble("speed", speedValue_);
    } catch (...) { mpv_terminate_destroy(mpv_); mpv_ = nullptr; throw; }

    connect(play_, &QPushButton::clicked, this, &VideoViewer::togglePause);
    connect(back, &QPushButton::clicked, this, [this] { seek(-5); });
    connect(forward, &QPushButton::clicked, this, [this] { seek(5); });
    connect(speed_, &QComboBox::currentIndexChanged, this, [this] { setPlaybackSpeed(speed_->currentData().toDouble()); });
    connect(volume_, &QSlider::valueChanged, this, [this](int value) { setVolume(value); });
    connect(seek_, &QSlider::sliderPressed, this, [this] { seeking_ = true; });
    connect(seek_, &QSlider::sliderReleased, this, [this] { if (loaded_ && duration_ > 0) setDouble("time-pos", duration_ * seek_->value() / 10000.); seeking_ = false; });
    for (const auto &[key, step] : {std::pair{QStringLiteral("Left"), -5.}, std::pair{QStringLiteral("Right"), 5.}, std::pair{QStringLiteral("Shift+Left"), -10.}, std::pair{QStringLiteral("Shift+Right"), 10.}}) {
        auto *shortcut = new QShortcut(QKeySequence(key), this);
        connect(shortcut, &QShortcut::activated, this, [this, step] { seek(step); });
    }
    auto *pause = new QShortcut(QKeySequence(Qt::Key_Space), this);
    connect(pause, &QShortcut::activated, this, &VideoViewer::togglePause);
    connect(&timer_, &QTimer::timeout, this, &VideoViewer::pollMpv);
    checkpoint_.start();
    timer_.start(100);
}

VideoViewer::~VideoViewer() { shutdown(); }
void VideoViewer::report(const QString &operation, int error) { error_ = tr("libmpv %1: %2").arg(operation, QString::fromUtf8(mpv_error_string(error))); emit statusMessage(error_); }
bool VideoViewer::setDouble(const char *name, double value) { if (!mpv_) return false; const int rc = mpv_set_property(mpv_, name, MPV_FORMAT_DOUBLE, &value); if (rc < 0) report(QString::fromLatin1(name), rc); return rc >= 0; }

void VideoViewer::pollMpv() {
    if (!mpv_ || shuttingDown_) return;
    for (;;) {
        const mpv_event *event = mpv_wait_event(mpv_, 0);
        if (event->event_id == MPV_EVENT_NONE) break;
        if (event->event_id == MPV_EVENT_FILE_LOADED) loaded_ = true;
        if (event->event_id == MPV_EVENT_END_FILE) {
            const auto *end = static_cast<mpv_event_end_file *>(event->data);
            if (end && end->reason == MPV_END_FILE_REASON_ERROR) report(tr("打开或解码文件"), end->error);
        }
    }
    if (!loaded_) return;
    double value = 0.;
    if (mpv_get_property(mpv_, "time-pos", MPV_FORMAT_DOUBLE, &value) >= 0 && std::isfinite(value)) position_ = value;
    if (mpv_get_property(mpv_, "duration", MPV_FORMAT_DOUBLE, &value) >= 0 && std::isfinite(value)) duration_ = value;
    if (mpv_get_property(mpv_, "speed", MPV_FORMAT_DOUBLE, &value) >= 0) speedValue_ = value;
    if (mpv_get_property(mpv_, "volume", MPV_FORMAT_DOUBLE, &value) >= 0) volumeValue_ = value;
    int paused = 0;
    if (mpv_get_property(mpv_, "pause", MPV_FORMAT_FLAG, &paused) >= 0) paused_ = paused;
    play_->setText(paused_ ? tr("播放") : tr("暂停"));
    time_->setText(timestamp(position_) + " / " + timestamp(duration_));
    if (!seeking_ && duration_ > 0) seek_->setValue(qRound(position_ / duration_ * 10000.));
    if (checkpoint_.elapsed() >= 2000) { persist(); checkpoint_.restart(); }
}

void VideoViewer::persist() { state()->set("video:" + path(), QVariantMap{{"position", loaded_ ? position_ : resume_}, {"volume", volumeValue_}, {"speed", speedValue_}}); state()->set("video.volume", volumeValue_); }
bool VideoViewer::save() { if (!shuttingDown_) pollMpv(); persist(); return true; }
void VideoViewer::shutdown() { if (shuttingDown_) return; if (mpv_) save(); shuttingDown_ = true; timer_.stop(); if (mpv_) { mpv_terminate_destroy(mpv_); mpv_ = nullptr; } }
void VideoViewer::setPlaybackSpeed(double speed) { if (!std::isfinite(speed)) return; speed = std::clamp(speed, .5, 3.); if (setDouble("speed", speed)) { speedValue_ = speed; const QSignalBlocker block(speed_); speed_->setCurrentIndex(speed_->findData(speed)); } }
double VideoViewer::playbackSpeed() const { return speedValue_; }
void VideoViewer::setVolume(double volume) { if (!std::isfinite(volume)) return; volume = std::clamp(volume, 0., 100.); if (setDouble("volume", volume)) { volumeValue_ = volume; const QSignalBlocker block(volume_); volume_->setValue(qRound(volume)); } }
double VideoViewer::volume() const { return volumeValue_; }
void VideoViewer::seek(double seconds) { if (!mpv_ || !loaded_ || !std::isfinite(seconds)) return; const QByteArray offset = QByteArray::number(seconds, 'f', 3); const char *args[] = {"seek", offset.constData(), "relative+exact", nullptr}; const int rc = mpv_command(mpv_, args); if (rc < 0) report("seek", rc); }
void VideoViewer::setPaused(bool paused) { if (!mpv_) return; int value = paused; const int rc = mpv_set_property(mpv_, "pause", MPV_FORMAT_FLAG, &value); if (rc < 0) report("pause", rc); else { paused_ = paused; play_->setText(paused ? tr("播放") : tr("暂停")); } }
void VideoViewer::togglePause() { setPaused(!paused_); }
bool VideoViewer::paused() const { return paused_; }
double VideoViewer::position() const { return position_; }
double VideoViewer::duration() const { return duration_; }
int VideoViewer::decodedWidth() const { int64_t value = 0; return mpv_ && mpv_get_property(mpv_, "video-params/w", MPV_FORMAT_INT64, &value) >= 0 ? static_cast<int>(value) : 0; }
bool VideoViewer::pitchCorrection() const { int value = 0; return mpv_ && mpv_get_property(mpv_, "audio-pitch-correction", MPV_FORMAT_FLAG, &value) >= 0 && value; }
QString VideoViewer::lastError() const { return error_; }
