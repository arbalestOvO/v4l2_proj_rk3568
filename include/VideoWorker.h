//
// Created by root on 11/25/25.
//

#ifndef RK3568_APP_VIDEOWORKER_H
#define RK3568_APP_VIDEOWORKER_H
#include "V4L2Driver.h"
#include "processors/IImageProcessor.h"
#include "processors/NormalProcessor.h"

#include <memory>
#include <QImage>
#include <QMutex>
#include <opencv2/opencv.hpp>
#include <QElapsedTimer>

// 定义工作模式
enum class WorkMode {
    Normal,         // 正常模式
    FaceDetection,  // 人脸检测
    OCR_Preprocess  // OCR模式 (文字提取预览)
};

class VideoWorker : public QObject {
    Q_OBJECT
public:
    explicit VideoWorker(QObject *parent = nullptr) : QObject(parent), m_running(false) {
        m_processor = std::make_unique<NormalProcessor>();
    }
    void setup();
    ~VideoWorker() override = default;

public slots:
    void startWork();
    void stopWork();
    void setWorkMode(int mode, QString request);

private:
    void processLoop();
    void handleAlarm(const cv::Mat& frame);
    std::unique_ptr<V4L2Driver> m_driver;
    std::unique_ptr<IImageProcessor> m_processor;
    std::atomic_bool m_running;
    QMutex m_processorMutex;
    QElapsedTimer m_fpsTimer;
    int m_frameCount = 0;
    double m_currentFps = 0.0;
signals:
    void frameReady(QImage img);
    void alarmTriggered(QString msg, QString path);
};



#endif //RK3568_APP_VIDEOWORKER_H
