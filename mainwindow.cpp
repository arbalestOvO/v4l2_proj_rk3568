#include "include/mainwindow.h"
#include "ui_mainwindow.h"
#include "QThread"
#include "QDebug"
#include "QDialog"
#include "QTimer"
#include "QDateTime"
#include "SecurityManager.h"

void MainWindow::beginTopBarWork()
{
    auto *worker = new TopBarSignal;
    auto *thread = new QThread;
    worker->moveToThread(thread);
    connect(this, &MainWindow::workerSignal, worker, &TopBarSignal::doWork);
    connect(worker, &TopBarSignal::dataUpdate, this, &MainWindow::handleDataUpdate);
    connect(thread, &QThread::finished, worker, &QObject::deleteLater);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
    emit workerSignal();
}

void MainWindow::beginVideoWork()
{
    m_videoWorker = new VideoWorker;
    m_videoThread = new QThread(this);

    m_videoWorker->setup();
    m_videoWorker->moveToThread(m_videoThread);
    connect(m_videoThread, &QThread::started, m_videoWorker, &VideoWorker::startWork);
    connect(m_videoWorker, &VideoWorker::alarmTriggered, this, &MainWindow::onAlarmTriggered);
    connect(m_videoWorker, &VideoWorker::frameReady, ui->VideoContainer, &VideoGLWidget::setImage);
    connect(m_videoWorker, &VideoWorker::frameReady, m_remoteServer, &RemoteServer::updateFrame);
    connect(m_videoThread, &QThread::finished, m_videoWorker, &QObject::deleteLater);
    connect(m_videoThread, &QThread::finished, m_videoThread, &QObject::deleteLater);
    m_videoThread->start();
}

void MainWindow::beginRemoteServerWork()
{
    m_remoteServer = new RemoteServer(this);
    connect(m_remoteServer, &RemoteServer::pinShowRequested, this, &MainWindow::showPinDialog);
    m_remoteServer->startServer(8080);
}

void MainWindow::beginProcessWork()
{
    connect(m_remoteServer, &RemoteServer::modeChangeRequested, m_videoWorker, &VideoWorker::setWorkMode, Qt::DirectConnection);
}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent), ui(new Ui::MainWindow)
{
    ui->setupUi(this);
    beginTopBarWork();
    beginRemoteServerWork();
    beginVideoWork();
    beginProcessWork();
}

MainWindow::~MainWindow()
{
    if (m_videoWorker) {
        m_videoWorker->stopWork();
    }

    if (m_videoThread) {
        m_videoThread->quit();
        m_videoThread->wait();
    }
    delete ui;
}

void MainWindow::onAlarmTriggered(QString msg, QString path)
{
    qDebug() << "UI Log:" << msg << "Saved at:" << path;
}

void MainWindow::showPinDialog(QString pinCode, QString clientIp)
{
    const auto dialog = new QDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle("Security Check");
    dialog->setWindowFlags(Qt::Dialog | Qt::WindowStaysOnTopHint | Qt::FramelessWindowHint); // 无边框更像嵌入式风格
    dialog->setStyleSheet("background-color: #333; color: white; border: 2px solid #007bff; border-radius: 10px;");
    dialog->setFixedSize(400, 250);

    const auto layout = new QVBoxLayout(dialog);

    const auto infoLabel = new QLabel(QString("Request from:\n%1").arg(clientIp), dialog);
    infoLabel->setAlignment(Qt::AlignCenter);
    infoLabel->setStyleSheet("font-size: 16px; color: #ccc;");

    const auto pinLabel = new QLabel(pinCode, dialog);
    pinLabel->setAlignment(Qt::AlignCenter);
    pinLabel->setStyleSheet("font-size: 48px; font-weight: bold; color: #00ff00; margin: 20px 0;");

    const auto timerLabel = new QLabel("Closing in 30s", dialog);
    timerLabel->setAlignment(Qt::AlignCenter);
    timerLabel->setStyleSheet("font-size: 14px; color: #aaa;");

    layout->addWidget(infoLabel);
    layout->addWidget(pinLabel);
    layout->addWidget(timerLabel);

    // 显示对话框
    dialog->show();

    // --- 定时关闭逻辑 ---
    // 1. 设置一个 30s 的定时器来关闭窗口
    const auto closeTimer = new QTimer(dialog);
    closeTimer->setSingleShot(true);
    connect(closeTimer, &QTimer::timeout, dialog, [dialog](){
        dialog->accept(); // 关闭窗口
        // 可选：超时后清除 PIN，防止之后再被利用
        // SecurityManager::instance().clearPin();
    });
    closeTimer->start(30000); // 30秒

    // 2. 设置一个 1s 的定时器来更新倒计时文字
    const auto countTimer = new QTimer(dialog);
    connect(countTimer, &QTimer::timeout, dialog, [timerLabel, start = QDateTime::currentSecsSinceEpoch()](){
        const int elapsed = QDateTime::currentSecsSinceEpoch() - start;
        if (const int remain = 30 - elapsed; remain >= 0) {
            timerLabel->setText(QString("Closing in %1s").arg(remain));
        }
    });
    countTimer->start(1000);
}

void MainWindow::handleDataUpdate(const TopBarData type, const QString &data) const
{
    switch (type) {
    case TopBarData::Bat:
        break;
    case TopBarData::CpuFrepAndTemp:
        updateCpuFreqAndTempText(data);
        break;
    case TopBarData::Time:
        updateTimeText(data);
        break;
    case TopBarData::WifiChanged:
        updateWifiState(data);
        break;
    }
}


void MainWindow::updateCpuFreqAndTempText(const QString &data) const
{
    ui->cpu_and_tep_text->setText(data);
}
void MainWindow::updateTimeText(const QString &data) const
{
    ui->time_text->setText(data);
}
void MainWindow::updateWifiState(const QString &data) const
{
    ui->wifi_icon->setVisible(data == "1");
}
