#pragma once
#include <QOpenGLWidget>
#include <mpv/render.h>

class MpvGlSurface final : public QOpenGLWidget {
    Q_OBJECT
public:
    explicit MpvGlSurface(QWidget *parent = nullptr);
    ~MpvGlSurface() override;
    void attach(mpv_handle *handle);
    void release();
    int presentedFrames() const;
signals:
    void ready();
    void failed(const QString &error);
protected:
    void initializeGL() override;
    void paintGL() override;
private:
    static void *resolve(void *context, const char *name);
    static void updateFrame(void *context);
    mpv_handle *handle_ = nullptr;
    mpv_render_context *renderer_ = nullptr;
    int frames_ = 0;
};
