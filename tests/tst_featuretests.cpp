#include <QtConcurrent/QtConcurrentRun>
#include <QtTest>
#include <QImageWriter>
#include <QMessageBox>
#include <QPushButton>

#include "qvapplication.h"
#include "wallpaper.h"

#ifdef WIN32_LOADED
#  include "qvwin32functions.h"
#  include <qt_windows.h>
#endif

namespace {
const char OrganisationName[] = "qViewFeatureTests";
const char ApplicationName[] = "qViewFeatureTests";

QString uniqueName()
{
    return "qvtest-" + QUuid::createUuid().toString().mid(1, 8);
}

QImage testImage(int width, int height)
{
    QImage image(width, height, QImage::Format_RGB32);
    image.fill(Qt::darkCyan);
    return image;
}

bool writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

QByteArray encode(const QImage &image, const char *format)
{
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, format);
    return data;
}

// A format that Windows can't be relied on to use as wallpaper
const char *nonNativeFormat()
{
    return QImageWriter::supportedImageFormats().contains("webp") ? "webp" : "ppm";
}

// Adds an EXIF block asking for a 90 degree clockwise rotation
QByteArray withExifRotation(QByteArray jpeg)
{
    const QByteArray exif = QByteArray::fromHex("ffe10022"
                                                "457869660000"
                                                "4d4d002a00000008"
                                                "0001"
                                                "011200030000000100060000"
                                                "00000000");
    return jpeg.insert(2, exif);
}

// Runs the blocking client call on another thread while this one serves it
SingleInstance::SendResult sendFromThread(const QString &name, const QStringList &files)
{
    auto future = QtConcurrent::run([name, files]() { return SingleInstance(name).send(files); });
    while (!future.isFinished())
        QTest::qWait(10);
    return future.result();
}

QList<MainWindow *> mainWindows()
{
    QList<MainWindow *> windows;
    const auto widgets = QApplication::topLevelWidgets();
    for (const auto &widget : widgets) {
        if (auto *window = qobject_cast<MainWindow *>(widget))
            windows.append(window);
    }
    return windows;
}

void setReuseWindow(bool value)
{
    QSettings settings;
    settings.setValue("options/reusewindow", value);
    qvApp->getSettingsManager().loadSettings();
}
} // namespace

class FeatureTests : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void wallpaperKeepsNativeImage();
    void wallpaperConvertsOtherFormats();
    void wallpaperAppliesExifRotation();
    void wallpaperChecksContentNotExtension();
    void wallpaperRejectsBadFiles();
    void wallpaperRemovesOlderCopies();
    void wallpaperIsSet();

    void singleInstanceRoundTrip();
    void singleInstanceWithoutServer();
    void singleInstanceOwnership();
    void singleInstanceRejectsBadMessages();
    void singleInstanceIgnoresClientsThatGaveUp();
    void singleInstanceNoticesOwnerExiting();
    void singleInstancePaths();

    void reuseWindowDefaultsToOff();
    void reuseWindowOpensInSameWindow();
    void reuseWindowWaitsForDialogs();
    void reuseWindowResetsOrientation();
    void reuseWindowIgnoresOtherDialogs();
    void reuseWindowTakesOverOwnership();
    void reuseWindowOffDoesNotListen();

private:
    QString path(const QString &fileName) const { return directory->filePath(fileName); }
    QString outputDir() const { return directory->filePath("output"); }

    QScopedPointer<QTemporaryDir> directory;
};

void FeatureTests::init()
{
    directory.reset(new QTemporaryDir());
    QVERIFY(directory->isValid());
}

void FeatureTests::cleanup()
{
    setReuseWindow(false);
    const auto windows = mainWindows();
    for (const auto &window : windows)
        window->close();
    QThreadPool::globalInstance()->waitForDone();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

void FeatureTests::wallpaperKeepsNativeImage()
{
    QVERIFY(testImage(40, 20).save(path("plain.png")));
    QCOMPARE(Wallpaper::prepare(path("plain.png"), outputDir()), path("plain.png"));
    QVERIFY(!QDir(outputDir()).exists());
}

void FeatureTests::wallpaperConvertsOtherFormats()
{
    const QString source = path(QString("image.") + nonNativeFormat());
    QVERIFY(testImage(40, 20).save(source, nonNativeFormat()));

    const QString result = Wallpaper::prepare(source, outputDir());
    QVERIFY(result.endsWith(".png"));
    QCOMPARE(QFileInfo(result).absolutePath(), outputDir());
    QCOMPARE(QImage(result).size(), QSize(40, 20));
}

void FeatureTests::wallpaperAppliesExifRotation()
{
    QVERIFY(writeFile(path("rotated.jpg"), withExifRotation(encode(testImage(40, 20), "jpg"))));

    const QString result = Wallpaper::prepare(path("rotated.jpg"), outputDir());
    QVERIFY(result.endsWith(".png"));
    QCOMPARE(QImage(result).size(), QSize(20, 40));
}

void FeatureTests::wallpaperChecksContentNotExtension()
{
    QVERIFY(writeFile(path("liar.png"), encode(testImage(40, 20), nonNativeFormat())));

    const QString result = Wallpaper::prepare(path("liar.png"), outputDir());
    QVERIFY(result != path("liar.png"));
    QCOMPARE(QImage(result, "png").size(), QSize(40, 20));
}

void FeatureTests::wallpaperRejectsBadFiles()
{
    QVERIFY(writeFile(path("corrupt.png"), "not an image"));
    QVERIFY(writeFile(path("truncated.png"), encode(testImage(40, 20), "png").left(40)));

    QCOMPARE(Wallpaper::prepare(path("missing.png"), outputDir()), QString());
    QCOMPARE(Wallpaper::prepare(path("corrupt.png"), outputDir()), QString());
    QCOMPARE(Wallpaper::prepare(path("truncated.png"), outputDir()), QString());
}

void FeatureTests::wallpaperRemovesOlderCopies()
{
    QVERIFY(QDir().mkpath(outputDir()));
    QVERIFY(writeFile(outputDir() + "/wallpaper-old.png", "old"));
    QVERIFY(writeFile(outputDir() + "/unrelated.png", "keep"));
    QVERIFY(testImage(40, 20).save(path("image.ppm"), "ppm"));

    const QString first = Wallpaper::prepare(path("image.ppm"), outputDir());
    const QString second = Wallpaper::prepare(path("image.ppm"), outputDir());
    QVERIFY(!second.isEmpty());
    QVERIFY(first != second);
    QCOMPARE(QDir(outputDir()).entryList(QDir::Files, QDir::Name),
             QStringList({ "unrelated.png", QFileInfo(second).fileName() }));

    // A failure leaves the previous copy in place
    QCOMPARE(Wallpaper::prepare(path("missing.png"), outputDir()), QString());
    QVERIFY(QFile::exists(second));
}

void FeatureTests::wallpaperIsSet()
{
#ifdef WIN32_LOADED
    // This changes the desktop of whoever runs it, so it is opt-in
    if (qgetenv("QV_TEST_WALLPAPER") != "1")
        QSKIP("Set QV_TEST_WALLPAPER=1 to change the desktop wallpaper");

    wchar_t previous[MAX_PATH] = {};
    QVERIFY(SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, previous, 0));

    QVERIFY(testImage(64, 64).save(path("desktop.png")));
    const bool isSet = QVWin32Functions::setWallpaper(path("desktop.png"));

    wchar_t current[MAX_PATH] = {};
    SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, current, 0);
    const bool isRestored = SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, previous,
                                                  SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);

    QVERIFY(isSet);
    QVERIFY(isRestored);
    QCOMPARE(QString::fromWCharArray(current), QDir::toNativeSeparators(path("desktop.png")));
#else
    QSKIP("Windows only");
#endif
}

void FeatureTests::singleInstanceRoundTrip()
{
    const QString name = uniqueName();
    SingleInstance owner(name);
    QVERIFY(owner.startServer());
    QSignalSpy spy(&owner, &SingleInstance::filesReceived);

    const QStringList files = { QString::fromUtf8(
                                        "C:/pictures/t\xc4\x81ne mahuta \xe2\x80\xb3.png"),
                                "file:///tmp/a%20b.png" };
    QVERIFY(sendFromThread(name, files) == SingleInstance::SendResult::Delivered);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.takeFirst().at(0).toStringList(), files);

    QVERIFY(sendFromThread(name, {}) == SingleInstance::SendResult::Delivered);
    QCOMPARE(spy.count(), 1);
    QVERIFY(spy.takeFirst().at(0).toStringList().isEmpty());
}

void FeatureTests::singleInstanceWithoutServer()
{
    const QString name = uniqueName();
    QVERIFY(SingleInstance(name).send({ "a.png" }) == SingleInstance::SendResult::NoServer);

    // With nobody to hand off to, the caller becomes the owner
    SingleInstance first(name);
    QVERIFY(!first.handOff({ "a.png" }));
    QVERIFY(first.isListening());
}

void FeatureTests::singleInstanceOwnership()
{
    const QString name = uniqueName();
    SingleInstance owner(name);
    SingleInstance other(name);
    QVERIFY(owner.startServer());
    QVERIFY(!other.startServer());
    QVERIFY(!other.isListening());

    owner.stopServer();
    QVERIFY(other.startServer());
}

void FeatureTests::singleInstanceRejectsBadMessages()
{
    const QString name = uniqueName();
    SingleInstance owner(name);
    QVERIFY(owner.startServer());
    QSignalSpy spy(&owner, &SingleInstance::filesReceived);

    const QList<QByteArray> messages = {
        QByteArray::fromHex("ffffffff"), // Oversized
        QByteArray::fromHex("00000000"), // Too short
        QByteArray::fromHex("00000004ffffffff"), // Impossible count
        QByteArray::fromHex("0000000800000001fffffff0"), // Truncated string
        QByteArray("garbage that is not a message")
    };
    for (const auto &message : messages) {
        QLocalSocket socket;
        socket.connectToServer(name);
        QVERIFY(socket.waitForConnected(1000));
        socket.write(message);
        socket.flush();
        QTRY_COMPARE(socket.state(), QLocalSocket::UnconnectedState);
    }

    // A client that sends nothing must not block others
    QLocalSocket silent;
    silent.connectToServer(name);
    QVERIFY(silent.waitForConnected(1000));

    QVERIFY(sendFromThread(name, { "a.png" }) == SingleInstance::SendResult::Delivered);
    QCOMPARE(spy.count(), 1);
}

void FeatureTests::singleInstanceIgnoresClientsThatGaveUp()
{
    const QString name = uniqueName();
    SingleInstance owner(name);
    QVERIFY(owner.startServer());
    QSignalSpy spy(&owner, &SingleInstance::filesReceived);

    // The owner is not processing events here, so the client times out
    QVERIFY(SingleInstance(name).send({ "a.png" }, 200) == SingleInstance::SendResult::Failed);
    QTest::qWait(300);
    QCOMPARE(spy.count(), 0);

    QVERIFY(sendFromThread(name, { "b.png" }) == SingleInstance::SendResult::Delivered);
    QTRY_COMPARE(spy.count(), 1);
}

void FeatureTests::singleInstanceNoticesOwnerExiting()
{
    const QString name = uniqueName();
    QLocalServer server;
    QVERIFY(server.listen(name));

    // Acknowledge the message, then go away without accepting the files
    connect(&server, &QLocalServer::newConnection, &server, [&server]() {
        QLocalSocket *socket = server.nextPendingConnection();
        connect(socket, &QLocalSocket::readyRead, socket, [socket]() {
            if (socket->readAll().size() > 1) {
                socket->putChar(0x06);
                socket->flush();
            } else {
                socket->abort();
            }
        });
    });
    QVERIFY(sendFromThread(name, { "a.png" }) == SingleInstance::SendResult::Failed);
}

void FeatureTests::singleInstancePaths()
{
    QCOMPARE(SingleInstance::absolutePath("a b.png"), QDir::current().absoluteFilePath("a b.png"));
    QCOMPARE(SingleInstance::absolutePath("file:///tmp/a.png"), QString("file:///tmp/a.png"));
}

void FeatureTests::reuseWindowDefaultsToOff()
{
    QVERIFY(!qvApp->getSettingsManager().getBool(SettingsManager::Setting::ReuseWindow, true));
    QVERIFY(!qvApp->getSettingsManager().getBool("reusewindow", true));
}

void FeatureTests::reuseWindowOpensInSameWindow()
{
    QVERIFY(testImage(3000, 2000).save(path("first.png")));
    QVERIFY(testImage(40, 20).save(path("second image.png")));
    QVERIFY(testImage(50, 30).save(path("third.png")));

    setReuseWindow(true);
    QVERIFY(qvApp->getSingleInstance().isListening());
    const QString name = SingleInstance::defaultName();

    // The second and third arrive while the first is still loading
    qvApp->openFromOutside({ path("first.png") });
    QCOMPARE(mainWindows().count(), 1);
    MainWindow *window = mainWindows().first();
    const auto loadedName = [window]() {
        return window->getCurrentFileDetails().fileInfo.fileName();
    };
    QVERIFY(!window->getCurrentFileDetails().isPixmapLoaded);
    qvApp->openFromOutside({ path("second image.png") });
    qvApp->openFromOutside({ path("third.png") });
    QTRY_COMPARE(loadedName(), QString("third.png"));

    window->showMinimized();
    QVERIFY(sendFromThread(name, { path("second image.png") })
            == SingleInstance::SendResult::Delivered);
    QTRY_COMPARE(loadedName(), QString("second image.png"));
    QVERIFY(!window->windowState().testFlag(Qt::WindowMinimized));
    QCOMPARE(mainWindows().count(), 1);
}

void FeatureTests::reuseWindowWaitsForDialogs()
{
    QVERIFY(testImage(40, 20).save(path("asked.png")));
    QVERIFY(testImage(50, 30).save(path("incoming.png")));
    setReuseWindow(true);

    qvApp->openFromOutside({ path("asked.png") });
    MainWindow *window = mainWindows().first();
    const auto loadedName = [window]() {
        return window->getCurrentFileDetails().fileInfo.fileName();
    };
    QTRY_VERIFY(window->getCurrentFileDetails().isPixmapLoaded);

    // The file named in the prompt must be the one that is deleted
    window->askDeleteFile(true);
    auto *prompt = window->findChild<QMessageBox *>();
    QVERIFY(prompt);
    qvApp->openFromOutside({ path("incoming.png") });
    QTest::qWait(300);
    QCOMPARE(loadedName(), QString("asked.png"));

    prompt->button(QMessageBox::Yes)->click();
    QTRY_COMPARE(loadedName(), QString("incoming.png"));
    QVERIFY(!QFile::exists(path("asked.png")));
    QVERIFY(QFile::exists(path("incoming.png")));

    // If the image does change behind the prompt, nothing is deleted
    QVERIFY(testImage(40, 20).save(path("other.png")));
    window->askDeleteFile(true);
    const auto prompts = window->findChildren<QMessageBox *>();
    window->openFile(path("other.png"));
    QTRY_COMPARE(loadedName(), QString("other.png"));
    prompts.last()->button(QMessageBox::Yes)->click();
    QTest::qWait(100);
    QVERIFY(QFile::exists(path("incoming.png")));
    QVERIFY(QFile::exists(path("other.png")));
}

void FeatureTests::reuseWindowResetsOrientation()
{
    QVERIFY(testImage(40, 20).save(path("turned.png")));
    QVERIFY(testImage(60, 30).save(path("upright.png")));
    setReuseWindow(true);

    qvApp->openFromOutside({ path("turned.png") });
    MainWindow *window = mainWindows().first();
    QTRY_VERIFY(window->getCurrentFileDetails().isPixmapLoaded);
    window->rotateRight();
    window->mirror();
    QCOMPARE(window->getCurrentFileDetails().loadedPixmapSize, QSize(20, 40));
    auto *view = window->findChild<QVGraphicsView *>();
    QVERIFY(view->transform().m11() < 0);

    qvApp->openFromOutside({ path("upright.png") });
    QTRY_COMPARE(window->getCurrentFileDetails().loadedPixmapSize, QSize(60, 30));
    QVERIFY(view->transform().m11() > 0);
}

void FeatureTests::reuseWindowIgnoresOtherDialogs()
{
    QVERIFY(testImage(40, 20).save(path("first.png")));
    QVERIFY(testImage(50, 30).save(path("second.png")));
    setReuseWindow(true);

    qvApp->openFromOutside({ path("first.png") });
    MainWindow *window = mainWindows().first();
    QTRY_VERIFY(window->getCurrentFileDetails().isPixmapLoaded);

    qvApp->openAboutDialog(window);
    qvApp->openFromOutside({ path("second.png") });
    QTRY_COMPARE(window->getCurrentFileDetails().fileInfo.fileName(), QString("second.png"));
}

void FeatureTests::reuseWindowTakesOverOwnership()
{
    SingleInstance other(SingleInstance::defaultName());
    QVERIFY(other.startServer());

    setReuseWindow(true);
    QVERIFY(!qvApp->getSingleInstance().isListening());

    other.stopServer();
    QTRY_VERIFY(qvApp->getSingleInstance().isListening());
}

void FeatureTests::reuseWindowOffDoesNotListen()
{
    setReuseWindow(true);
    QVERIFY(qvApp->getSingleInstance().isListening());

    setReuseWindow(false);
    QVERIFY(!qvApp->getSingleInstance().isListening());
    QVERIFY(!qvApp->handOffToRunningInstance({ "a.png" }));
    QVERIFY(!qvApp->getSingleInstance().isListening());
    QVERIFY(SingleInstance(SingleInstance::defaultName()).send({})
            == SingleInstance::SendResult::NoServer);
}

int main(int argc, char *argv[])
{
    QCoreApplication::setOrganizationName(OrganisationName);
    QCoreApplication::setApplicationName(ApplicationName);
    QStandardPaths::setTestModeEnabled(true);

    QSettings().clear();
    // Skip the welcome dialog
    QSettings().setValue("firstlaunch", true);

    int result;
    {
        QVApplication app(argc, argv);
        FeatureTests featureTests;
        result = QTest::qExec(&featureTests, argc, argv);
    }

    // Leave no settings behind
    QSettings().clear();
#ifdef Q_OS_WIN
    QSettings("HKEY_CURRENT_USER\\Software", QSettings::NativeFormat).remove(OrganisationName);
#else
    QFile::remove(QSettings().fileName());
#endif
    return result;
}

#include "tst_featuretests.moc"
