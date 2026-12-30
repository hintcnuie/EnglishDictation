#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QIcon>
#include <QPixmap>
#include <QTimer>

#include "core/BundledAudio.h"
#include "core/DictationData.h"
#include "ui/MainWindow.h"

using namespace yed;

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("hintcnuie"));
    QCoreApplication::setApplicationName(QStringLiteral("EnglishDictation"));
    QCoreApplication::setApplicationVersion(QStringLiteral("1.1.2"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("英语听写"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("人教PEP四年级上册英语听写桌面应用"));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption selfTestOpt(QStringLiteral("self-test"),
                                   QStringLiteral("校验内置词库并退出"));
    QCommandLineOption screenshotOpt(QStringLiteral("screenshot"),
                                     QStringLiteral("把主窗口截图保存到指定路径并退出"), QStringLiteral("path"));
    QCommandLineOption unitOpt(QStringLiteral("unit"), QStringLiteral("截图时选中的单元（1-6）"),
                               QStringLiteral("n"), QStringLiteral("1"));
    QCommandLineOption delayOpt(QStringLiteral("delay"), QStringLiteral("截图前的等待毫秒数"),
                                QStringLiteral("ms"), QStringLiteral("1800"));
    parser.addOption(selfTestOpt);
    parser.addOption(screenshotOpt);
    parser.addOption(unitOpt);
    parser.addOption(delayOpt);
    parser.process(app);

    #ifdef Q_OS_WIN
    QFont font(QStringLiteral("Microsoft YaHei UI"));
#else
    QFont font(QStringLiteral("PingFang SC"));
#endif
    font.setPixelSize(14);
    app.setFont(font);
    if (QFile::exists(QStringLiteral(":/style.qss"))) {
        QFile f(QStringLiteral(":/style.qss"));
        if (f.open(QIODevice::ReadOnly)) app.setStyleSheet(QString::fromUtf8(f.readAll()));
    }
    if (QFile::exists(QStringLiteral(":/icon.png"))) {
        app.setWindowIcon(QIcon(QStringLiteral(":/icon.png")));
    }

    if (parser.isSet(selfTestOpt)) {
        WordBook book;
        QString error;
        if (!book.loadFromFile(QStringLiteral(":/data/english_grade4_upper.json"), &error)) {
            qCritical("self-test failed: %s", qPrintable(error));
            return 1;
        }
        const BundledAudio &bundled = BundledAudio::instance();
        int missing = 0;
        for (const Unit &u : book.units) {
            for (const Word &w : u.words) {
                if (bundled.wavFor(w.spokenEn(), QStringLiteral("EN"),
                                   bundled.bundledVoice(QStringLiteral("EN"))).isEmpty() ||
                    bundled.wavFor(w.spokenZh(), QStringLiteral("ZH"),
                                   bundled.bundledVoice(QStringLiteral("ZH"))).isEmpty()) {
                    ++missing;
                }
            }
        }
        qInfo("self-test ok: %d units, %d words, bundled %d clips (%d words missing)",
              int(book.units.size()), book.totalWords(), bundled.clipCount(), missing);
        return (book.units.size() == 6 && book.totalWords() == 140 && bundled.isAvailable() &&
                bundled.clipCount() == 277 && missing == 0)
                   ? 0
                   : 2;
    }

    MainWindow win;
    const bool screenshot = parser.isSet(screenshotOpt);
    if (screenshot) {
        const int unit = parser.value(unitOpt).toInt();
        if (unit >= 1 && unit <= 6) win.selectUnit(unit - 1);
    }
    win.show();

    if (screenshot) {
        const QString path = parser.value(screenshotOpt);
        const int delay = qMax(100, parser.value(delayOpt).toInt());
        QTimer::singleShot(delay, &win, [&win, path]() {
            const QFileInfo fi(path);
            QDir().mkpath(fi.absolutePath());
            const QPixmap pm = win.grab();
            if (!pm.save(path)) {
                qCritical("screenshot save failed: %s", qPrintable(path));
                QCoreApplication::exit(3);
                return;
            }
            qInfo("screenshot saved: %s (%dx%d)", qPrintable(path), pm.width(), pm.height());
            QCoreApplication::quit();
        });
    }
    return app.exec();
}