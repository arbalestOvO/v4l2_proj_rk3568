#include "../include/topbarsignal.h"

#include "../include/FileUtils.h"
#include "QThread"

TopBarSignal::TopBarSignal(QObject *parent) : QObject { parent } { }


bool isWifiEnabledLinux() {
    // 1. 接口名，根据实际情况修改
    QString ifaceName = "wlan0";
    QString path = QString("/sys/class/net/%1/operstate").arg(ifaceName);
    QString state = FileUtils::readText(path).trimmed();
    return state == "up";
}

void TopBarSignal::doWork()
{
    while (true) {
        QString raw = FileUtils::readText("/sys/class/thermal/thermal_zone0/temp");
        double temp = raw.trimmed().toDouble() / 1000.0;
        QString tempDisplayStr = QString::number(temp, 'f', 1) + "°C";
        auto cpu_freq_text = FileUtils::readText("/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_cur_freq").trimmed();
        auto cpu_temp_and_freq_text = tempDisplayStr + "/" + cpu_freq_text + "kHz";
        emit dataUpdate(TopBarData::CpuFrepAndTemp, cpu_temp_and_freq_text);
        auto now = QDateTime::currentDateTime();
        QString time_text = now.toString("yyyy-MM-dd HH:mm:ss");
        emit dataUpdate(TopBarData::Time, time_text);
        if (isWifiEnabledLinux()) {
            emit dataUpdate(TopBarData::WifiChanged, "1");
        } else {
            emit dataUpdate(TopBarData::WifiChanged, "0");
        }
        QThread::msleep(1000);
    }
}
