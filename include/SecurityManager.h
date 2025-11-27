//
// Created by root on 11/26/25.
//

#ifndef RK3568_APP_SECURITYMANAGER_H
#define RK3568_APP_SECURITYMANAGER_H

#include <QString>
#include <QRandomGenerator>
#include <QDebug>

class SecurityManager {
public:
    static SecurityManager& instance() {
        static SecurityManager instance;
        return instance;
    }

    QString generateRandomPin(const QString &ip) {
        const int randomVal = QRandomGenerator::global()->bounded(0, 1000000);
        const QString m_currentPin = QString::asprintf("%06d", randomVal);
        pin_map[ip] = m_currentPin;
        qDebug() << "New pin: " << m_currentPin;
        return m_currentPin;
    }

    QString currentPin(const QString &ip) const {
        return pin_map[ip];
    }

    bool verifyPin(const QString &ip, const QString &pin) const {
        if (!pin_map.contains(ip)) return false;
        return pin_map[ip] == pin;
    }

    void clearPin(const QString &ip) {
        if (!pin_map.contains(ip)) return;
        pin_map.remove(ip);
    }

private:
    SecurityManager() {}
    QMap<QString, QString> pin_map {};
};

#endif //RK3568_APP_SECURITYMANAGER_H
