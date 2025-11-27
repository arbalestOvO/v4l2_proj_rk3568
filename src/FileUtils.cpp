//
// Created by root on 11/23/25.
//

#include "../include/FileUtils.h"
#include <QFile>
#include <QTextStream>
#include <QDebug>
#include <QFileInfo>

// 【技巧】匿名命名空间
// 这里的函数只在当前 cpp 文件内部可见，相当于类的 "private static" 函数
namespace {
    void logError(const QString &msg) {
        qWarning() << "[FileUtils]" << msg;
    }
}

namespace FileUtils {

    QString readText(const QString &filePath)
    {
        QFile file(filePath);
        if (!file.exists()) {
            logError("File not found: " + filePath);
            return QString();
        }

        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            logError("Cannot open file: " + filePath);
            return QString();
        }

        QTextStream in(&file);
        in.setCodec("UTF-8");
        QString content = in.readAll();
        file.close();
        return content;
    }

    QByteArray readBinary(const QString &filePath)
    {
        QFile file(filePath);
        if (!file.open(QIODevice::ReadOnly)) {
            logError("Cannot open binary file: " + filePath);
            return QByteArray();
        }
        return file.readAll();
    }
} // namespace FileUtils