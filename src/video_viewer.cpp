#include "video_viewer.h"
#include "mpv_gl_surface.h"
#include <QApplication>
#include <QBoxLayout>
#include <QComboBox>
#include <QFile>
#include <QFrame>
#include <QLabel>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPalette>
#include <QPushButton>
#include <QResizeEvent>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSlider>
#include <QStyle>
#include <QStyleOptionSlider>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace {
QString timestamp(double seconds) {
    const qint64 total = qMax<qint64>(0, static_cast<qint64>(seconds));
    return QStringLiteral("%1:%2:%3").arg(total / 3600, 2, 10, QLatin1Char('0'))
        .arg(total / 60 % 60, 2, 10, QLatin1Char('0')).arg(total % 60, 2, 10, QLatin1Char('0'));
}

// Jump to the pointer rather than QSlider's platform-dependent page step.
class TimelineSlider final : public QSlider {
public:
    explicit TimelineSlider(QWidget *parent) : QSlider(Qt::Horizontal, parent) {}
protected:
    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() != Qt::LeftButton) { QSlider::mousePressEvent(event); return; }
        setFocus(Qt::MouseFocusReason);
        setSliderDown(true);
        updatePosition(event);
        event->accept();
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        if (!isSliderDown()) { QSlider::mouseMoveEvent(event); return; }
        updatePosition(event);
        event->accept();
    }
    void mouseReleaseEvent(QMouseEvent *event) override {
        if (event->button() != Qt::LeftButton || !isSliderDown()) { QSlider::mouseReleaseEvent(event); return; }
        updatePosition(event);
        setSliderDown(false);
        event->accept();
    }
private:
    void updatePosition(const QMouseEvent *event) {
        QStyleOptionSlider option;
        initStyleOption(&option);
        const QRect handle = style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, this);
        const QRect groove = style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderGroove, this);
        const int start = groove.left() + handle.width() / 2;
        const int span = qMax(1, groove.width() - handle.width());
        setValue(QStyle::sliderValueFromPosition(minimum(), maximum(), qRound(event->position().x()) - start, span, option.upsideDown));
    }
};

const char *decodeSetting(VideoViewer::DecodeMode mode) {
    switch (mode) {
    case VideoViewer::DecodeMode::AutoSafe: return "auto-safe";
    case VideoViewer::DecodeMode::AutoCopy: return "auto-copy";
    case VideoViewer::DecodeMode::Software: return "no";
    }
    return nullptr;
}
}

VideoViewer::VideoViewer(QString path, StateStore *state, QWidget *parent)
    : DocumentViewer(std::move(path), state, parent), video_(new QFrame(this)),
      seek_(new TimelineSlider(this)), volume_(new QSlider(Qt::Horizontal, this)),
      brightness_(new QSlider(Qt::Horizontal, this)), volumeLabel_(new QLabel(this)),
      brightnessLabel_(new QLabel(this)), decoderInfo_(new QLabel(this)), errorLabel_(new QLabel(this)),
      mute_(new QPushButton(this)), fullscreenButton_(new QPushButton(tr("全屏"), this)),
      time_(new QLabel(this)), play_(new QPushButton(this)), speed_(new QComboBox(this)),
      decode_(new QComboBox(this)), playbackRow_(new QHBoxLayout), settingsRow_(new QHBoxLayout),
      playbackOptions_(new QHBoxLayout), imageControls_(new QHBoxLayout), transport_(new QHBoxLayout) {
    setObjectName("videoViewer");
    setMinimumWidth(240);
    setFocusPolicy(Qt::StrongFocus);
    video_->setObjectName("videoSurface");
    video_->setMinimumSize(160, 90);
    video_->setFocusPolicy(Qt::StrongFocus);
    video_->setAutoFillBackground(true);
    QPalette surfacePalette = video_->palette();
    surfacePalette.setColor(QPalette::Window, Qt::black);
    video_->setPalette(surfacePalette);
#if defined(Q_OS_MACOS)
    if(QApplication::platformName()!="offscreen"){
        delete video_;
        glSurface_=new MpvGlSurface(this);
        video_=nullptr;
    }
#endif
    if(video_)video_->setAttribute(Qt::WA_NativeWindow);
    seek_->setObjectName("videoTimeline");
    seek_->setAccessibleName(tr("播放进度"));
    seek_->setToolTip(tr("点击或拖动精确定位；Home 到开头，End 到结尾"));
    seek_->setRange(0, 1000000);
    seek_->setEnabled(false);
    volume_->setObjectName("videoVolume");
    volume_->setAccessibleName(tr("音量"));
    volume_->setRange(0, 100);
    brightness_->setObjectName("videoBrightness");
    brightness_->setAccessibleName(tr("亮度"));
    brightness_->setRange(-100, 100);
    volume_->setMinimumWidth(60);
    brightness_->setMinimumWidth(60);
    speed_->setObjectName("videoSpeed");
    speed_->setAccessibleName(tr("播放速度"));
    speed_->setEditable(true);
    speed_->lineEdit()->setReadOnly(true);
    for (int quarter = 2; quarter <= 12; ++quarter) {
        const double value = quarter / 4.;
        speed_->addItem(QString::number(value) + QStringLiteral("×"), value);
    }
    decode_->setObjectName("videoDecodeMode");
    decode_->setAccessibleName(tr("解码方式"));
    decode_->addItem(tr("硬件 · 自动安全"), static_cast<int>(DecodeMode::AutoSafe));
    decode_->addItem(tr("硬件 · 自动复制"), static_cast<int>(DecodeMode::AutoCopy));
    decode_->addItem(tr("软件解码"), static_cast<int>(DecodeMode::Software));
    decode_->setToolTip(tr("auto-safe / auto-copy 会在硬件或格式不支持时回退软件；下方显示实际使用的解码器。MP4、MKV、FLV 等由 libmpv/FFmpeg 解码。"));
    decoderInfo_->setObjectName("videoDecoderInfo");
    decoderInfo_->setProperty("class", "secondaryText");
    decoderInfo_->setWordWrap(true);
    decoderInfo_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    errorLabel_->setObjectName("videoError");
    errorLabel_->setWordWrap(true);
    errorLabel_->setTextFormat(Qt::PlainText);
    errorLabel_->hide();
    mute_->setObjectName("videoMute");
    mute_->setCheckable(true);
    fullscreenButton_->setObjectName("videoFullscreen");
    play_->setObjectName("videoPlayPause");
    play_->setProperty("class", "accentButton");
    time_->setObjectName("videoTime");
    auto *back = new QPushButton(tr("−5 秒"), this);
    auto *forward = new QPushButton(tr("+5 秒"), this);
    auto *reset = new QPushButton(tr("重置"), this);
    reset->setObjectName("videoReset");
    reset->setToolTip(tr("恢复音量 80%、取消静音、亮度 0、速度 1×；保留进度和解码方式"));
    auto *help = new QPushButton(tr("快捷键"), this);
    help->setObjectName("videoShortcutHelp");

    auto *transport = transport_;
    transport->setContentsMargins(0, 0, 0, 0);
    transport->addWidget(play_); transport->addWidget(back); transport->addWidget(forward);
    auto *playbackOptions = playbackOptions_;
    playbackOptions->setContentsMargins(0, 0, 0, 0);
    playbackOptions->addWidget(time_); playbackOptions->addStretch();
    playbackOptions->addWidget(speed_); playbackOptions->addWidget(fullscreenButton_); playbackOptions->addWidget(help);
    playbackRow_->addLayout(transport); playbackRow_->addLayout(playbackOptions, 1);
    auto *audioControls = new QHBoxLayout;
    audioControls->setContentsMargins(0, 0, 0, 0);
    audioControls->addWidget(mute_); audioControls->addWidget(volume_, 1); audioControls->addWidget(volumeLabel_);
    auto *imageControls = imageControls_;
    imageControls->setContentsMargins(0, 0, 0, 0);
    imageControls->addWidget(new QLabel(tr("亮度"), this)); imageControls->addWidget(brightness_, 1);
    imageControls->addWidget(brightnessLabel_); imageControls->addWidget(reset); imageControls->addWidget(decode_);
    settingsRow_->addLayout(audioControls, 1); settingsRow_->addLayout(imageControls, 2);
    auto *panel = new QFrame(this);
    panel->setObjectName("videoControlPanel");
    auto *panelLayout = new QVBoxLayout(panel);
    panelLayout->setContentsMargins(12, 10, 12, 10);
    panelLayout->addWidget(seek_); panelLayout->addLayout(playbackRow_); panelLayout->addLayout(settingsRow_);
    panelLayout->addWidget(decoderInfo_); panelLayout->addWidget(errorLabel_);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSizeConstraint(QLayout::SetNoConstraint);
    layout->setSpacing(0);
    layout->addWidget(glSurface_?static_cast<QWidget *>(glSurface_):static_cast<QWidget *>(video_),1); layout->addWidget(panel);

    const QVariantMap saved = state->get("video:" + this->path(), QVariantMap{}).toMap();
    const auto savedNumber = [&saved](const char *key, double fallback, double low, double high) {
        const double value = saved.value(QLatin1String(key), fallback).toDouble();
        return std::isfinite(value) ? std::clamp(value, low, high) : fallback;
    };
    resume_ = savedNumber("position", 0., 0., 1.e12);
    speedValue_ = savedNumber("speed", 1., .5, 3.);
    volumeValue_ = savedNumber("volume", state->get("video.volume", 80.).toDouble(), 0., 100.);
    brightnessValue_ = savedNumber("brightness", state->get("video.brightness", 0.).toDouble(), -100., 100.);
    muted_ = saved.value("muted", state->get("video.muted", false)).toBool();
    const bool headless = QApplication::platformName() == "offscreen";
    const int savedMode = saved.value("decodeMode", static_cast<int>(DecodeMode::AutoSafe)).toInt();
    if (savedMode >= 0 && savedMode <= static_cast<int>(DecodeMode::Software)) decodeMode_ = static_cast<DecodeMode>(savedMode);
    if (headless) decodeMode_ = DecodeMode::Software;
    refreshControls();
    refreshDecoderInfo();

    mpv_ = mpv_create();
    if (!mpv_) throw std::runtime_error("mpv_create failed");
    try {
        auto option = [this](const char *name, const char *value) {
            const int rc = mpv_set_option_string(mpv_, name, value);
            if (rc < 0) throw std::runtime_error(QString("libmpv %1: %2").arg(name, mpv_error_string(rc)).toStdString());
        };
#if defined(Q_OS_LINUX)
        if (!headless && QApplication::platformName() != "xcb") throw std::runtime_error("libmpv wid embedding requires Qt xcb/XWayland; launch with QT_QPA_PLATFORM=xcb");
#endif
        option("config", "no");
        option("load-scripts", "no");
        option("terminal", "no");
        option("input-default-bindings", "no");
        option("input-vo-keyboard", "no");
        option("audio-pitch-correction", "yes");
        option("keep-open", "yes");
        option("hwdec", decodeSetting(decodeMode_));
        if (headless) { option("vo", "null"); option("ao", "null"); }
        else if(glSurface_)option("vo","libmpv");
        else {
            const QByteArray wid = QByteArray::number(static_cast<qulonglong>(video_->winId()));
            option("wid", wid.constData());
            option("vo", "gpu-next");
        }
        const int initialized = mpv_initialize(mpv_);
        if (initialized < 0) throw std::runtime_error(QString("libmpv initialize: %1").arg(mpv_error_string(initialized)).toStdString());
        setVolume(volumeValue_);
        setPlaybackSpeed(speedValue_);
        setBrightness(brightnessValue_);
        setMuted(muted_);
        if(glSurface_){
            glSurface_->attach(mpv_);
            connect(glSurface_,&MpvGlSurface::ready,this,&VideoViewer::loadMedia,Qt::QueuedConnection);
            connect(glSurface_,&MpvGlSurface::failed,this,&VideoViewer::reportMessage);
        }else loadMedia();
    } catch (...) { mpv_terminate_destroy(mpv_); mpv_ = nullptr; throw; }

    connect(play_, &QPushButton::clicked, this, &VideoViewer::togglePause);
    connect(back, &QPushButton::clicked, this, [this] { seek(-5); });
    connect(forward, &QPushButton::clicked, this, [this] { seek(5); });
    connect(mute_, &QPushButton::clicked, this, &VideoViewer::setMuted);
    connect(fullscreenButton_, &QPushButton::clicked, this, [this] { emit fullscreenRequested(!fullscreen_); });
    connect(reset, &QPushButton::clicked, this, &VideoViewer::resetPlaybackSettings);
    connect(help, &QPushButton::clicked, this, &VideoViewer::showShortcutHelp);
    connect(speed_, &QComboBox::currentIndexChanged, this, [this] { setPlaybackSpeed(speed_->currentData().toDouble()); });
    connect(decode_, &QComboBox::currentIndexChanged, this, [this] { setDecodeMode(static_cast<DecodeMode>(decode_->currentData().toInt())); });
    connect(volume_, &QSlider::valueChanged, this, [this](int value) { setVolume(value); });
    connect(brightness_, &QSlider::valueChanged, this, [this](int value) { setBrightness(value); });
    connect(seek_, &QSlider::sliderPressed, this, [this] { seeking_ = true; });
    connect(seek_, &QSlider::sliderReleased, this, [this] { seekTo(duration_ * seek_->value() / seek_->maximum()); seeking_ = false; });
    connect(seek_, &QSlider::valueChanged, this, [this](int value) {
        if (seeking_) time_->setText(timestamp(duration_ * value / seek_->maximum()) + " / " + timestamp(duration_));
        else if (seek_->hasFocus()) seekTo(duration_ * value / seek_->maximum());
    });
    auto shortcut = [this](const QKeySequence &key, auto action) {
        auto *binding = new QShortcut(key, this);
        binding->setContext(Qt::WidgetWithChildrenShortcut);
        connect(binding, &QShortcut::activated, this, action);
    };
    for (const auto &[key, step] : {std::pair{QStringLiteral("Left"), -5.}, std::pair{QStringLiteral("Right"), 5.},
            std::pair{QStringLiteral("Shift+Left"), -10.}, std::pair{QStringLiteral("Shift+Right"), 10.},
            std::pair{QStringLiteral("J"), -10.}, std::pair{QStringLiteral("L"), 10.}})
        shortcut(QKeySequence(key), [this, step] { seek(step); });
    shortcut(QKeySequence(Qt::Key_Space), [this] { togglePause(); });
    shortcut(QKeySequence(Qt::Key_K), [this] { togglePause(); });
    shortcut(QKeySequence(Qt::Key_M), [this] { setMuted(!muted_); });
    shortcut(QKeySequence(Qt::Key_Up), [this] { setVolume(volumeValue_ + 5); });
    shortcut(QKeySequence(Qt::Key_Down), [this] { setVolume(volumeValue_ - 5); });
    shortcut(QKeySequence(Qt::Key_Home), [this] { seekTo(0); });
    shortcut(QKeySequence(Qt::Key_End), [this] { seekTo(duration_); });
    shortcut(QKeySequence(Qt::Key_Plus), [this] { setPlaybackSpeed(speedValue_ + .25); });
    shortcut(QKeySequence(Qt::Key_Equal), [this] { setPlaybackSpeed(speedValue_ + .25); });
    shortcut(QKeySequence(Qt::Key_Minus), [this] { setPlaybackSpeed(speedValue_ - .25); });
    shortcut(QKeySequence(Qt::Key_Period), [this] { setPlaybackSpeed(speedValue_ + .25); });
    shortcut(QKeySequence(Qt::Key_Comma), [this] { setPlaybackSpeed(speedValue_ - .25); });
    shortcut(QKeySequence(Qt::Key_B), [this] { setBrightness(brightnessValue_ + 5); });
    shortcut(QKeySequence(Qt::SHIFT | Qt::Key_B), [this] { setBrightness(brightnessValue_ - 5); });
    shortcut(QKeySequence(Qt::Key_R), [this] { resetPlaybackSettings(); });
    shortcut(QKeySequence(Qt::Key_F), [this] { emit fullscreenRequested(!fullscreen_); });
    shortcut(QKeySequence(Qt::Key_Escape), [this] { if (fullscreen_) emit fullscreenRequested(false); });
    connect(&timer_, &QTimer::timeout, this, &VideoViewer::pollMpv);
    QWidget *shortcutTargets[] = {video_, seek_, volume_, brightness_, mute_, fullscreenButton_, play_,
        speed_, speed_->lineEdit(), decode_, back, forward, reset, help};
    for (QWidget *target : shortcutTargets) if(target)target->installEventFilter(this);
    if(glSurface_)glSurface_->installEventFilter(this);
    timer_.start(100);
}

VideoViewer::~VideoViewer() { shutdown(); }

void VideoViewer::resizeEvent(QResizeEvent *event) {
    DocumentViewer::resizeEvent(event);
    // Keep the two native control rows on wide panes; stack their groups in split panes.
    const auto direction = event->size().width() < 680 ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
    playbackRow_->setDirection(direction);
    settingsRow_->setDirection(direction);
    const auto groupDirection = event->size().width() < 460 ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
    playbackOptions_->setDirection(groupDirection);
    imageControls_->setDirection(groupDirection);
    transport_->setDirection(event->size().width() < 310 ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
}

bool VideoViewer::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() == QEvent::ShortcutOverride) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (!(key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
            switch (key->key()) {
            case Qt::Key_Space: case Qt::Key_K: case Qt::Key_M:
            case Qt::Key_Up: case Qt::Key_Down: case Qt::Key_Left: case Qt::Key_Right:
            case Qt::Key_J: case Qt::Key_L: case Qt::Key_Home: case Qt::Key_End:
            case Qt::Key_Plus: case Qt::Key_Equal: case Qt::Key_Minus:
            case Qt::Key_Period: case Qt::Key_Comma: case Qt::Key_B:
            case Qt::Key_R: case Qt::Key_F: case Qt::Key_Escape:
                // QSlider/QLineEdit must not consume the active player's bindings.
                key->ignore();
                return true;
            default: break;
            }
        }
    }
    return DocumentViewer::eventFilter(watched, event);
}

void VideoViewer::reportMessage(const QString &message) {
    error_ = message;
    errorLabel_->setText(message);
    errorLabel_->show();
    emit statusMessage(error_);
}

void VideoViewer::report(const QString &operation, int error) {
    reportMessage(tr("libmpv %1: %2").arg(operation, QString::fromUtf8(mpv_error_string(error))));
}

bool VideoViewer::setDouble(const char *name, double value) {
    if (!mpv_) { reportMessage(tr("播放器已关闭：%1").arg(QString::fromLatin1(name))); return false; }
    const int rc = mpv_set_property(mpv_, name, MPV_FORMAT_DOUBLE, &value);
    if (rc < 0) report(QString::fromLatin1(name), rc);
    return rc >= 0;
}

bool VideoViewer::setFlag(const char *name, bool value) {
    if (!mpv_) { reportMessage(tr("播放器已关闭：%1").arg(QString::fromLatin1(name))); return false; }
    int flag = value;
    const int rc = mpv_set_property(mpv_, name, MPV_FORMAT_FLAG, &flag);
    if (rc < 0) report(QString::fromLatin1(name), rc);
    return rc >= 0;
}

void VideoViewer::pollMpv() {
    if (!mpv_ || shuttingDown_) return;
    bool decoderChanged = false;
    for (;;) {
        const mpv_event *event = mpv_wait_event(mpv_, 0);
        if (event->event_id == MPV_EVENT_NONE) break;
        if (event->event_id == MPV_EVENT_FILE_LOADED) { loaded_ = true; decoderChanged = true; }
        if (event->event_id == MPV_EVENT_VIDEO_RECONFIG) decoderChanged = true;
        if (event->event_id == MPV_EVENT_QUEUE_OVERFLOW) reportMessage(tr("libmpv 事件队列溢出；播放器状态可能延迟。"));
        if (event->event_id == MPV_EVENT_END_FILE) {
            const auto *end = static_cast<mpv_event_end_file *>(event->data);
            if (end && end->reason == MPV_END_FILE_REASON_ERROR) { loaded_ = false; seek_->setEnabled(false); report(tr("打开或解码文件"), end->error); }
        }
    }
    if (!loaded_) return;
    double value = 0.;
    if (mpv_get_property(mpv_, "time-pos", MPV_FORMAT_DOUBLE, &value) >= 0 && std::isfinite(value)) position_ = value;
    if (mpv_get_property(mpv_, "duration", MPV_FORMAT_DOUBLE, &value) >= 0 && std::isfinite(value)) duration_ = value;
    if (mpv_get_property(mpv_, "speed", MPV_FORMAT_DOUBLE, &value) >= 0 && std::isfinite(value)) speedValue_ = value;
    if (mpv_get_property(mpv_, "volume", MPV_FORMAT_DOUBLE, &value) >= 0 && std::isfinite(value)) volumeValue_ = value;
    if (mpv_get_property(mpv_, "brightness", MPV_FORMAT_DOUBLE, &value) >= 0 && std::isfinite(value)) brightnessValue_ = value;
    int flag = 0;
    if (mpv_get_property(mpv_, "pause", MPV_FORMAT_FLAG, &flag) >= 0) paused_ = flag;
    if (mpv_get_property(mpv_, "mute", MPV_FORMAT_FLAG, &flag) >= 0) muted_ = flag;
    refreshControls();
    seek_->setEnabled(duration_ > 0);
    if (!seeking_) {
        time_->setText(timestamp(position_) + " / " + timestamp(duration_));
        const QSignalBlocker block(seek_);
        seek_->setValue(duration_ > 0 ? qRound(position_ / duration_ * seek_->maximum()) : 0);
    }
    ++checkpointTicks_;
    if (decoderChanged || checkpointTicks_ % 10 == 0) refreshDecoderInfo();
    if (checkpointTicks_ >= 20) { persist(); checkpointTicks_ = 0; }
}

void VideoViewer::refreshControls() {
    const QSignalBlocker volumeBlock(volume_), brightnessBlock(brightness_), speedBlock(speed_), muteBlock(mute_), decodeBlock(decode_);
    volume_->setValue(qRound(volumeValue_));
    brightness_->setValue(qRound(brightnessValue_));
    volumeLabel_->setText(tr("%1%").arg(qRound(volumeValue_)));
    brightnessLabel_->setText(QString::number(qRound(brightnessValue_)));
    mute_->setChecked(muted_);
    mute_->setText(muted_ ? tr("取消静音") : tr("静音"));
    const int speedIndex = speed_->findData(speedValue_);
    speed_->setCurrentIndex(speedIndex);
    if (speedIndex < 0) speed_->setEditText(QString::number(speedValue_, 'g', 4) + QStringLiteral("×"));
    decode_->setCurrentIndex(decode_->findData(static_cast<int>(decodeMode_)));
    play_->setText(paused_ ? tr("播放") : tr("暂停"));
    fullscreenButton_->setText(fullscreen_ ? tr("退出全屏") : tr("全屏"));
}

QString VideoViewer::stringProperty(const char *name) const {
    if (!mpv_) return {};
    char *value = mpv_get_property_string(mpv_, name);
    const QString result = value ? QString::fromUtf8(value) : QString{};
    mpv_free(value);
    return result;
}

void VideoViewer::refreshDecoderInfo() {
    if (!loaded_) { decoderInfo_->setText(tr("正在打开媒体 · MP4 / MKV / FLV · libmpv / FFmpeg")); return; }
    const QString hardware = activeHardwareDecoder();
    const QString codec = videoCodec();
    QString active;
    if (hardware.isEmpty()) active = tr("解码器状态暂不可用");
    else if (hardware == "no") active = decodeMode_ == DecodeMode::Software ? tr("软件解码") : tr("软件解码（自动硬件未启用或不可用）");
    else active = tr("硬件解码：%1").arg(hardware);
    decoderInfo_->setText(tr("%1 · %2 · %3 × %4").arg(active, codec.isEmpty() ? tr("编码未知") : codec).arg(decodedWidth()).arg(decodedHeight()));
}

void VideoViewer::persist() {
    state()->set("video:" + path(), QVariantMap{{"position", loaded_ ? position_ : resume_}, {"volume", volumeValue_},
        {"speed", speedValue_}, {"brightness", brightnessValue_}, {"muted", muted_}, {"decodeMode", static_cast<int>(decodeMode_)}});
    state()->set("video.volume", volumeValue_);
    state()->set("video.brightness", brightnessValue_);
    state()->set("video.muted", muted_);
}

bool VideoViewer::save() { if (!shuttingDown_) pollMpv(); persist(); return true; }
void VideoViewer::shutdown() { if (shuttingDown_) return; if (mpv_) save(); shuttingDown_ = true; timer_.stop(); if(glSurface_)glSurface_->release(); if (mpv_) { mpv_terminate_destroy(mpv_); mpv_ = nullptr; } }

void VideoViewer::setPlaybackSpeed(double speed) {
    if (!std::isfinite(speed)) { reportMessage(tr("播放速度必须为有限数值。")); return; }
    speed = std::clamp(speed, .5, 3.);
    if (setDouble("speed", speed)) speedValue_ = speed;
    refreshControls();
}
double VideoViewer::playbackSpeed() const { return speedValue_; }

void VideoViewer::setVolume(double volume) {
    if (!std::isfinite(volume)) { reportMessage(tr("音量必须为有限数值。")); return; }
    volume = std::clamp(volume, 0., 100.);
    if (setDouble("volume", volume)) volumeValue_ = volume;
    refreshControls();
}
double VideoViewer::volume() const { return volumeValue_; }

void VideoViewer::setMuted(bool muted) { if (setFlag("mute", muted)) muted_ = muted; refreshControls(); }
bool VideoViewer::muted() const { return muted_; }

void VideoViewer::setBrightness(double brightness) {
    if (!std::isfinite(brightness)) { reportMessage(tr("亮度必须为有限数值。")); return; }
    brightness = std::clamp(brightness, -100., 100.);
    if (setDouble("brightness", brightness)) brightnessValue_ = brightness;
    refreshControls();
}
double VideoViewer::brightness() const { return brightnessValue_; }

void VideoViewer::resetPlaybackSettings() { setVolume(80); setMuted(false); setBrightness(0); setPlaybackSpeed(1); }

void VideoViewer::setDecodeMode(DecodeMode mode) {
    const char *setting = decodeSetting(mode);
    if (!setting) { reportMessage(tr("无效的解码方式。")); return; }
    if (!mpv_) { reportMessage(tr("播放器已关闭：hwdec")); return; }
    const int rc = mpv_set_property_string(mpv_, "hwdec", setting);
    if (rc < 0) report("hwdec", rc);
    else decodeMode_ = mode;
    refreshControls();
    refreshDecoderInfo();
}
VideoViewer::DecodeMode VideoViewer::decodeMode() const { return decodeMode_; }
QString VideoViewer::activeHardwareDecoder() const { return stringProperty("hwdec-current"); }
QString VideoViewer::videoCodec() const { return stringProperty("video-codec"); }

bool VideoViewer::commandSeek(double seconds, const char *mode) {
    if (!std::isfinite(seconds)) { reportMessage(tr("定位时间必须为有限数值。")); return false; }
    if (!mpv_ || !loaded_) { reportMessage(tr("媒体尚未就绪，无法定位。")); return false; }
    const QByteArray value = QByteArray::number(seconds, 'f', 6);
    const char *args[] = {"seek", value.constData(), mode, nullptr};
    const int rc = mpv_command(mpv_, args);
    if (rc < 0) report("seek", rc);
    return rc >= 0;
}
void VideoViewer::seek(double seconds) { commandSeek(seconds, "relative+exact"); }
void VideoViewer::seekTo(double seconds) {
    if (!std::isfinite(seconds)) { reportMessage(tr("定位时间必须为有限数值。")); return; }
    commandSeek(duration_ > 0 ? std::clamp(seconds, 0., duration_) : qMax(0., seconds), "absolute+exact");
}
void VideoViewer::setPaused(bool paused) { if (setFlag("pause", paused)) paused_ = paused; refreshControls(); }
void VideoViewer::togglePause() { setPaused(!paused_); }
bool VideoViewer::paused() const { return paused_; }
double VideoViewer::position() const { return position_; }
double VideoViewer::duration() const { return duration_; }
int VideoViewer::decodedWidth() const { int64_t value = 0; return mpv_ && mpv_get_property(mpv_, "video-params/w", MPV_FORMAT_INT64, &value) >= 0 ? static_cast<int>(value) : 0; }
int VideoViewer::decodedHeight() const { int64_t value = 0; return mpv_ && mpv_get_property(mpv_, "video-params/h", MPV_FORMAT_INT64, &value) >= 0 ? static_cast<int>(value) : 0; }
bool VideoViewer::pitchCorrection() const { int value = 0; return mpv_ && mpv_get_property(mpv_, "audio-pitch-correction", MPV_FORMAT_FLAG, &value) >= 0 && value; }
QString VideoViewer::lastError() const { return error_; }
void VideoViewer::setFullscreen(bool fullscreen) { fullscreen_ = fullscreen; refreshControls(); }
bool VideoViewer::fullscreen() const { return fullscreen_; }

void VideoViewer::loadMedia(){
    if(!mpv_ || shuttingDown_)return;
    const QByteArray filename=path().toUtf8();
    const QByteArray start=QByteArray("start=")+QByteArray::number(resume_,'f',3);
    const char *args[]={"loadfile",filename.constData(),"replace","-1",start.constData(),nullptr};
    const int rc=mpv_command(mpv_,args);
    if(rc<0)report("loadfile",rc);
}
int VideoViewer::presentedFrames() const {return glSurface_?glSurface_->presentedFrames():0;}

void VideoViewer::showShortcutHelp() {
    auto *help = new QMessageBox(QMessageBox::Information, tr("视频快捷键"),
        tr("快捷键仅在当前视频面板及其控件获得焦点时生效。\n\n"
           "Space / K\t播放 / 暂停\n"
           "M\t静音 / 取消静音\n"
           "↑ / ↓\t音量 ±5%\n"
           "← / →\t精确后退 / 前进 5 秒\n"
           "Shift+← / Shift+→ 或 J / L\t精确后退 / 前进 10 秒\n"
           "Home / End\t开头 / 结尾\n"
           "+ / − 或 . / ,\t速度 ±0.25×（0.5–3×）\n"
           "B / Shift+B\t亮度 +5 / −5（−100–100）\n"
           "R\t重置音量、静音、亮度和速度\n"
           "F / Esc\t全屏 / 退出全屏\n\n"
           "时间轴支持点击和拖动。硬件自动模式允许透明回退软件；实际解码器显示在控制面板下方。"),
        QMessageBox::Ok, this);
    help->setAttribute(Qt::WA_DeleteOnClose);
    help->setWindowModality(Qt::WindowModal);
    help->open();
}
