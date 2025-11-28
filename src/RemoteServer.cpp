//
// Created by root on 11/26/25.
//

#include "RemoteServer.h"
#include "SecurityManager.h"
#include <QFile>
#include <QBuffer>
#include <QImage>


RemoteServer::ClientHandler::ClientHandler(qintptr socketDesc, RemoteServer* server)
    : m_server(server)
{
    socket = new QTcpSocket();
    if (socket->setSocketDescriptor(socketDesc)) {
        connect(socket, &QTcpSocket::readyRead, this, &ClientHandler::handleReadyRead);
        connect(socket, &QTcpSocket::disconnected, this, &ClientHandler::deleteLater);
    }
}

void RemoteServer::ClientHandler::sendJpeg(const QByteArray& jpegData) const
{
    if (!isStreamClient || socket->state() != QAbstractSocket::ConnectedState) return;

    // MJPEG 帧格式封装
    QByteArray chunk;
    chunk.append("--boundary\r\n");
    chunk.append("Content-Type: image/jpeg\r\n");
    chunk.append(("Content-Length: " + QString::number(jpegData.size()) + "\r\n\r\n").toUtf8());
    chunk.append(jpegData);
    chunk.append("\r\n");

    socket->write(chunk);
}


void RemoteServer::ClientHandler::handleReadyRead()
{
    const QByteArray requestData = socket->readAll();
    const QString request = QString::fromUtf8(requestData);
    const QString clientIp = socket->peerAddress().toString();

    if (request.startsWith("GET /request_pin")) {
        handlePinRequest(clientIp);
    } else if (request.startsWith("GET / HTTP") || request.startsWith("GET /?")) {
        handleWebPageRequest();
    } else if (request.startsWith("GET /stream")) {
        handleStreamRequest();
    } else if (request.contains("action=")) {
        handleCommandRequest(request, clientIp);
    }
}

void RemoteServer::ClientHandler::handlePinRequest(const QString& clientIp) const
{
    QString newPin = SecurityManager::instance().generateRandomPin(clientIp);
    emit m_server->pinShowRequested(newPin, clientIp);

    const char* resp = "HTTP/1.1 200 OK\r\n"
                       "Content-Type: application/json\r\n"
                       "Access-Control-Allow-Origin: *\r\n\r\n"
                       "{\"status\":\"wait_input\", \"msg\":\"Check device screen for PIN\"}";
    socket->write(resp);
    socket->disconnectFromHost();
}

void RemoteServer::ClientHandler::handleWebPageRequest() const
{
    // 尝试从资源文件读取
    QFile file(":/html/index.html");
    QByteArray htmlContent;

    if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        htmlContent = file.readAll();
    } else {
        htmlContent = "<html><body style='color:white;background:#333;text-align:center'>"
                      "<h1>Error: index.html not found</h1>"
                      "<p>Please ensure web.qrc is added to CMakeLists.txt</p>"
                      "</body></html>";
        qWarning() << "Failed to load index.html from resource!";
    }

    QByteArray response;
    response.append("HTTP/1.1 200 OK\r\n");
    response.append("Content-Type: text/html; charset=utf-8\r\n");
    response.append(("Content-Length: " + QString::number(htmlContent.size()) + "\r\n\r\n").toUtf8());
    response.append(htmlContent);

    socket->write(response);
    socket->disconnectFromHost();
}

void RemoteServer::ClientHandler::handleStreamRequest()
{
    isStreamClient = true;
    QByteArray header;
    header.append("HTTP/1.1 200 OK\r\nContent-Type: multipart/x-mixed-replace;boundary=boundary\r\n\r\n");
    socket->write(header);
}

void RemoteServer::ClientHandler::handleCommandRequest(const QString& request, const QString& ip) const
{
    QString action = "unknown";
    int mode = -1;
    if (request.contains("action=start")) action = "start";
    else if (request.contains("action=stop")) action = "stop";
    else if (request.contains("action=mode_normal")) { action = "mode_switch"; mode = 0; }
    else if (request.contains("action=mode_face"))   { action = "mode_switch"; mode = 1; }
    else if (request.contains("action=mode_ocr"))    { action = "mode_switch"; mode = 2; }

    QString token;

    if (const int tokenIdx = request.indexOf("token="); tokenIdx != -1) {
        int endIdx = request.indexOf(" ", tokenIdx);
        if (endIdx == -1) endIdx = request.length();
        token = request.mid(tokenIdx + 6, std::min(endIdx - (tokenIdx + 6), 6)).trimmed();
    }
    qDebug() << "received command action: " << action << ", mode: " << mode << ",token: " << token;
    if (SecurityManager::instance().verifyPin(ip, token)) {
        if (action == "mode_switch" && mode != -1) {
            // 发送模式切换信号
            emit m_server->modeChangeRequested(mode, request);
            socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n\r\n{\"status\":\"ok\", \"mode\":" + QByteArray::number(mode) + "}");
        } else {
            // 发送普通指令信号 (start/stop)
            emit m_server->commandReceived(action);
            socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n\r\n{\"status\":\"ok\"}");
        }
    } else {
        socket->write("HTTP/1.1 401 Unauthorized\r\nContent-Type: application/json\r\n\r\n{\"status\":\"fail\",\"msg\":\"Wrong PIN\"}");
    }
    socket->disconnectFromHost();
}


RemoteServer::RemoteServer(QObject* parent) : QTcpServer(parent) {}
RemoteServer::~RemoteServer() { close(); }

bool RemoteServer::startServer(const quint16 port)
{
    return listen(QHostAddress::Any, port);
}

void RemoteServer::incomingConnection(qintptr socketDescriptor)
{
    auto client = new ClientHandler(socketDescriptor, this);
    connect(client->socket, &QTcpSocket::disconnected, this, [this, client](){
        QMutexLocker locker(&m_mutex);
        m_clients.removeAll(client);
    });
    QMutexLocker locker(&m_mutex);
    m_clients.append(client);
}

void RemoteServer::updateFrame(const QImage& img) {
    QByteArray jpegData;
    QBuffer buffer(&jpegData);
    buffer.open(QIODevice::WriteOnly);
    img.save(&buffer, "JPG", 50);
    QMutexLocker locker(&m_mutex);
    for (const ClientHandler* client : m_clients) {
        client->sendJpeg(jpegData);
    }
}