#ifndef TOPBARSIGNAL_H
#define TOPBARSIGNAL_H

#include <QObject>


enum class TopBarData {
    CpuFrepAndTemp,
    Bat,
    Time,
    WifiChanged,
};

Q_DECLARE_METATYPE(TopBarData)

class TopBarSignal : public QObject
{
    Q_OBJECT
public:
    explicit TopBarSignal(QObject *parent = nullptr);

public slots:
    void doWork();

signals:
    void dataUpdate(TopBarData type, const QString &data);
};

#endif // TOPBARSIGNAL_H
