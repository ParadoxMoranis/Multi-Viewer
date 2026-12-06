#include "mpv_gl_surface.h"
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QMetaObject>
#include <mpv/render_gl.h>

MpvGlSurface::MpvGlSurface(QWidget *parent) : QOpenGLWidget(parent) {
    setUpdateBehavior(QOpenGLWidget::NoPartialUpdate);
    setMinimumSize(160,90);
}
MpvGlSurface::~MpvGlSurface() { release(); }
void MpvGlSurface::attach(mpv_handle *handle) { handle_=handle; }
void *MpvGlSurface::resolve(void *context,const char *name) {
    auto *surface=static_cast<MpvGlSurface *>(context);
    return reinterpret_cast<void *>(surface->context()->getProcAddress(name));
}
void MpvGlSurface::updateFrame(void *context) {
    auto *surface=static_cast<MpvGlSurface *>(context);
    QMetaObject::invokeMethod(surface,[surface]{surface->update();},Qt::QueuedConnection);
}
void MpvGlSurface::initializeGL() {
    if(!handle_) { emit failed(tr("Video rendering initialized before libmpv")); return; }
    mpv_opengl_init_params init{&MpvGlSurface::resolve,this};
    mpv_render_param params[]{
        {MPV_RENDER_PARAM_API_TYPE,const_cast<char *>(MPV_RENDER_API_TYPE_OPENGL)},
        {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS,&init},
        {MPV_RENDER_PARAM_INVALID,nullptr}};
    const int rc=mpv_render_context_create(&renderer_,handle_,params);
    if(rc<0){emit failed(tr("Native OpenGL video rendering failed: %1").arg(QString::fromUtf8(mpv_error_string(rc))));return;}
    mpv_render_context_set_update_callback(renderer_,&MpvGlSurface::updateFrame,this);
    emit ready();
}
void MpvGlSurface::paintGL() {
    if(!renderer_){context()->functions()->glClearColor(0,0,0,1);context()->functions()->glClear(GL_COLOR_BUFFER_BIT);return;}
    mpv_render_context_update(renderer_);
    mpv_opengl_fbo fbo{static_cast<int>(defaultFramebufferObject()),qRound(width()*devicePixelRatioF()),qRound(height()*devicePixelRatioF()),0};
    int flip=1;
    mpv_render_param params[]{{MPV_RENDER_PARAM_OPENGL_FBO,&fbo},{MPV_RENDER_PARAM_FLIP_Y,&flip},{MPV_RENDER_PARAM_INVALID,nullptr}};
    const int rc=mpv_render_context_render(renderer_,params);
    if(rc>=0)++frames_;
}
void MpvGlSurface::release() {
    if(!renderer_)return;
    makeCurrent();
    mpv_render_context_set_update_callback(renderer_,nullptr,nullptr);
    mpv_render_context_free(renderer_);renderer_=nullptr;handle_=nullptr;
    doneCurrent();
}
int MpvGlSurface::presentedFrames() const {return frames_;}
