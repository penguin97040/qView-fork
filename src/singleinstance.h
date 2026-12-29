#ifndef SINGLEINSTANCE_H
#define SINGLEINSTANCE_H

#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QObject>
#include <QStringList>

// Passes files from newly launched processes to the one process that owns the local server
class SingleInstance : public QObject
{
    Q_OBJECT

public:
    enum class SendResult { Delivered, NoServer, Failed };

    static const quint32 MaxMessageSize = 1024 * 1024;

    explicit SingleInstance(const QString &name = defaultName(), QObject *parent = nullptr);
    ~SingleInstance() override;

    static QString defaultName();

    // Makes a relative path absolute, leaving URLs as they are
    static QString absolutePath(const QString &file);

    // Takes ownership and listens, unless another process already owns the name
    bool startServer();

    void stopServer();

    bool isListening() const { return server != nullptr; }

    // Blocks until the owner acknowledges the files or the attempt fails
    SendResult send(const QStringList &files, int timeoutMs = 3000) const;

    // The startup sequence. Returns true if the files were handed to another process, otherwise
    // the caller should open them itself.
    bool handOff(const QStringList &files);

signals:
    // An empty list asks for a new empty window
    void filesReceived(const QStringList &files);

private:
    void acceptConnections();

    void readMessage(QLocalSocket *socket);

    const QString name;

    QLockFile lockFile;

    QLocalServer *server;
};

#endif // SINGLEINSTANCE_H
