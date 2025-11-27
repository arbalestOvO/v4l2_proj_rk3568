#ifndef VIDEOGLWIDGET_H
#define VIDEOGLWIDGET_H

#include <QOpenGLWidget>
#include <QOpenGLFunctions>
#include <QPainter>

class VideoGLWidget : public QOpenGLWidget, protected QOpenGLFunctions {
    Q_OBJECT
public:
    explicit VideoGLWidget(QWidget *parent = nullptr) : QOpenGLWidget(parent) {}

    void setImage(const QImage &img) {
        m_image = img;
        update();
    }

protected:
    void initializeGL() override {
        initializeOpenGLFunctions();
        glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
    }

    void paintGL() override {
        glClear(GL_COLOR_BUFFER_BIT);
        if (m_image.isNull()) return;
        QPainter painter(this);
        painter.drawImage(rect(), m_image);
    }

private:
    QImage m_image;
};

#endif // VIDEOGLWIDGET_H