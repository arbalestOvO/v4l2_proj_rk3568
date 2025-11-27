//
// Created by root on 11/23/25.
//

#ifndef RK3568_APP_FILEUTILS_H
#define RK3568_APP_FILEUTILS_H

#include <QString>
#include <QByteArray>
#include <QJsonObject>
#include <QJsonDocument>

// 使用 namespace 包裹
namespace FileUtils {

    /**
     * @brief 读取纯文本文件
     */
    QString readText(const QString &filePath);

    /**
     * @brief 读取二进制文件
     */
    QByteArray readBinary(const QString &filePath);

} // namespace FileUtils

#endif //RK3568_APP_FILEUTILS_H