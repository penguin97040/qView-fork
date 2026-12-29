#include "singleinstance.h"
#include "qvwin32functions.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QtEndian>

namespace {
const int StreamVersion = QDataStream::Qt_5_12;
const char Acknowledgement = 0x06;
const int HeaderSize = sizeof(quint32);
const int ConnectTimeoutMs = 500;
const int RetryTimeoutMs = 2000;
const int ClientTimeoutMs = 5000;

void dropSocket(QLocalSocket *socket)
{
    socket->disconnect(SIGNAL(readyRead()));
    socket->abort();
    socket->deleteLater();
}
} // namespace

SingleInstance::SingleInstance(const QString &name, QObject *parent)
    : QObject(parent),
      name(name),
      lockFile(QDir::temp().absoluteFilePath(name + ".lock")),
      server(nullptr)
{
    // Only treat the lock as stale if the process holding it has gone
    lockFile.setStaleLockTime(0);
}

SingleInstance::~SingleInstance()
{
    stopServer();
}

QString SingleInstance::defaultName()
{
    QByteArray identity = (QCoreApplication::organizationName() + "\n"
                           + QCoreApplication::applicationName() + "\n" + QDir::homePath())
                                  .toUtf8();
#ifdef WIN32_LOADED
    identity += "\n" + QByteArray::number(QVWin32Functions::getSessionId());
#endif
    // Kept short because Unix socket paths have a small length limit
    const QByteArray hash = QCryptographicHash::hash(identity, QCryptographicHash::Md5).toHex();
    return "qview-" + QString::fromLatin1(hash.left(16));
}

QString SingleInstance::absolutePath(const QString &file)
{
    if (file.isEmpty() || QUrl(file).isLocalFile())
        return file;

    return QFileInfo(file).absoluteFilePath();
}

bool SingleInstance::startServer()
{
    if (server)
        return true;

    if (!lockFile.tryLock(0))
        return false;

#ifndef Q_OS_WIN
    // Holding the lock means any existing socket was left behind by a dead process
    QLocalServer::removeServer(name);
#endif

    server = new QLocalServer(this);
    server->setSocketOptions(QLocalServer::UserAccessOption);
    connect(server, &QLocalServer::newConnection, this, &SingleInstance::acceptConnections);

    if (!server->listen(name)) {
        delete server;
        server = nullptr;
        lockFile.unlock();
        return false;
    }

    return true;
}

void SingleInstance::stopServer()
{
    if (!server)
        return;

    server->close();
    server->deleteLater();
    server = nullptr;
    lockFile.unlock();
}

SingleInstance::SendResult SingleInstance::send(const QStringList &files, int timeoutMs) const
{
    QByteArray message;
    QDataStream stream(&message, QIODevice::WriteOnly);
    stream.setVersion(StreamVersion);
    stream << quint32(0) << files;
    stream.device()->seek(0);
    stream << quint32(message.size() - HeaderSize);

    if (static_cast<quint32>(message.size() - HeaderSize) > MaxMessageSize)
        return SendResult::Failed;

    QLocalSocket socket;
    socket.connectToServer(name);
    if (!socket.waitForConnected(ConnectTimeoutMs))
        return SendResult::NoServer;

#ifdef WIN32_LOADED
    QVWin32Functions::allowPipeServerToTakeForeground(socket.socketDescriptor());
#endif

    QElapsedTimer timer;
    timer.start();
    const auto remaining = [&]() { return qMax(0, timeoutMs - static_cast<int>(timer.elapsed())); };

    socket.write(message);
    while (socket.bytesToWrite() > 0) {
        if (!socket.waitForBytesWritten(remaining()))
            break;
    }

    while (socket.bytesAvailable() < 1) {
        if (!socket.waitForReadyRead(remaining()))
            break;
    }

    char reply = 0;
    if (!socket.getChar(&reply) || reply != Acknowledgement)
        return SendResult::Failed;

    // The owner only opens the files once this arrives. If we gave up waiting and opened them
    // ourselves, they would otherwise open twice.
    socket.putChar(Acknowledgement);
    while (socket.bytesToWrite() > 0) {
        if (!socket.waitForBytesWritten(ConnectTimeoutMs))
            return SendResult::Failed;
    }
    // Make sure the owner didn't exit before it could act on that. If it is only slow to say so,
    // it still has the files.
    while (socket.bytesAvailable() < 1) {
        if (!socket.waitForReadyRead(ConnectTimeoutMs))
            break;
    }
    if (socket.bytesAvailable() < 1 && socket.state() == QLocalSocket::UnconnectedState)
        return SendResult::Failed;

    return SendResult::Delivered;
}

bool SingleInstance::handOff(const QStringList &files)
{
    SendResult result = send(files);
    if (result != SendResult::NoServer)
        return result == SendResult::Delivered;

    if (startServer())
        return false;

    // Another process holds the lock but may not be listening yet
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < RetryTimeoutMs) {
        QThread::msleep(50);

        result = send(files);
        if (result != SendResult::NoServer)
            return result == SendResult::Delivered;

        if (startServer())
            return false;
    }

    return false;
}

void SingleInstance::acceptConnections()
{
    while (server && server->hasPendingConnections()) {
        QLocalSocket *socket = server->nextPendingConnection();
        socket->setReadBufferSize(MaxMessageSize + HeaderSize);

        connect(socket, &QLocalSocket::readyRead, this, [this, socket]() { readMessage(socket); });
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        // Drop clients that stay connected without finishing
        QTimer::singleShot(ClientTimeoutMs, socket, [socket]() { dropSocket(socket); });

        readMessage(socket);
    }
}

void SingleInstance::readMessage(QLocalSocket *socket)
{
    if (socket->bytesAvailable() < HeaderSize)
        return;

    const QByteArray header = socket->peek(HeaderSize);
    const quint32 size = qFromBigEndian<quint32>(header.constData());
    if (size < sizeof(quint32) || size > MaxMessageSize) {
        dropSocket(socket);
        return;
    }

    if (socket->bytesAvailable() < HeaderSize + static_cast<qint64>(size))
        return;

    socket->read(HeaderSize);
    const QByteArray payload = socket->read(size);

    QDataStream stream(payload);
    stream.setVersion(StreamVersion);

    // Read the list by hand so that a bogus count can't cause a huge allocation
    quint32 count = 0;
    stream >> count;
    if (count > size / sizeof(quint32)) {
        dropSocket(socket);
        return;
    }

    QStringList files;
    for (quint32 i = 0; i < count && stream.status() == QDataStream::Ok; i++) {
        QString file;
        stream >> file;
        files.append(file);
    }

    if (stream.status() != QDataStream::Ok || !stream.atEnd()) {
        dropSocket(socket);
        return;
    }

    // One message per connection, acted on once the client confirms that it is still waiting
    socket->disconnect(SIGNAL(readyRead()));
    connect(socket, &QLocalSocket::readyRead, this, [this, socket, files]() {
        char reply = 0;
        if (!socket->getChar(&reply))
            return;

        if (reply != Acknowledgement) {
            dropSocket(socket);
            return;
        }

        // The client closes the connection once it has this
        socket->disconnect(SIGNAL(readyRead()));
        socket->putChar(Acknowledgement);
        socket->flush();
        emit filesReceived(files);
    });
    socket->putChar(Acknowledgement);
    socket->flush();
}
