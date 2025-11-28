//
// Created by root on 11/26/25.
//

#ifndef RK3568_APP_REMOTESERVER_H
#define RK3568_APP_REMOTESERVER_H

#include <QTcpSocket>
#include <QTcpServer>
#include <QMutex>

class RemoteServer : public QTcpServer {
    Q_OBJECT
public:
    explicit RemoteServer(QObject *parent = nullptr);
    ~RemoteServer() override;

    bool startServer(quint16 port = 8080);
    void updateFrame(const QImage& img);

signals:
    void commandReceived(QString cmd);
    void pinShowRequested(QString pinCode, QString clientIp);
    void modeChangeRequested(int mode, QString request);

protected:
    void incomingConnection(qintptr socketDescriptor) override;

private:
    class ClientHandler : public QObject {
    public:
        ClientHandler(qintptr socketDesc, RemoteServer* server);
        void sendJpeg(const QByteArray& jpegData) const;
        QTcpSocket* socket;
        bool isStreamClient = false;
    private:
        RemoteServer* m_server;
        void handleReadyRead();
        void handlePinRequest(const QString& clientIp) const;
        void handleWebPageRequest() const;
        void handleStreamRequest();
        void handleCommandRequest(const QString& request, const QString& ip) const;
    };

    QList<ClientHandler*> m_clients;
    QMutex m_mutex;
};



#endif //RK3568_APP_REMOTESERVER_H
