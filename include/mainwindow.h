#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "RemoteServer.h"


#include <QMainWindow>
#include "topbarsignal.h"
#include "VideoWorker.h"

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;
private:
    void beginTopBarWork();
    void beginVideoWork();
    void beginRemoteServerWork();
    void beginProcessWork();
    void updateCpuFreqAndTempText(const QString &data) const;
    void updateTimeText(const QString &data) const;
    void updateWifiState(const QString &data) const;
    Ui::MainWindow *ui;
    QThread *m_videoThread;
    VideoWorker *m_videoWorker;
    RemoteServer *m_remoteServer;

signals:
    void workerSignal();
public slots:
    void handleDataUpdate(TopBarData type, const QString &data) const;
    void onAlarmTriggered(QString msg, QString path);
    void showPinDialog(QString pinCode, QString clientIp);
};
#endif // MAINWINDOW_H
