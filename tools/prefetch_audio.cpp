// 预生成应用内置语音：读取词库，调用 TTS Gateway 合成全部 EN/ZH 朗读音频，
// 写入 resources/audio/*.wav、resources/audio/manifest.json，并生成 audio.qrc。
//
// 用法（在项目根目录执行）：
//   ./build/macos-debug/yed_prefetch_audio --gateway http://192.168.50.63:8080 --concurrency 4

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <QVector>

#include <algorithm>
#include <cstdio>

#include "core/DictationData.h"
#include "core/VoiceSelector.h"

using namespace yed;

namespace {

struct Clip {
    QString lang;
    QString text;
    QString voice;
    QString file;       // 相对项目根目录
    QString fileName;   // 仅文件名
    QString resource;   // audio/<fileName>
    qint64 bytes = 0;
    double duration = 0.0;
    QVector<int> wordIndexes;
    bool existed = false;
};

int gFailures = 0;
int gCompleted = 0;
int gSkipped = 0;
int gTotal = 0;
int gActive = 0;
int gNext = 0;
int gConcurrency = 4;
QVector<Clip> gClips;
QString gBaseUrl;
QString gOutDir;
QNetworkAccessManager *gNet = nullptr;
QEventLoop *gLoop = nullptr;

void fail(const QString &msg) {
    ++gFailures;
    std::fprintf(stderr, "ERROR: %s\n", qPrintable(msg));
}

bool looksLikeWavFile(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QByteArray head = f.read(12);
    return f.size() > 44 && head.size() >= 12 && head.left(4) == "RIFF" &&
           head.mid(8, 4) == "WAVE";
}

QString hashFileName(const Clip &c) {
    const QString keyStr = QStringLiteral("v1|%1|%2|%3|1.0").arg(c.lang, c.voice, c.text);
    const QByteArray hash =
        QCryptographicHash::hash(keyStr.toUtf8(), QCryptographicHash::Sha256).toHex();
    return QString::fromLatin1(hash) + QStringLiteral(".wav");
}

void maybeFinish() {
    if (gActive == 0 && gNext >= gClips.size() && gLoop && gLoop->isRunning()) {
        gLoop->quit();
    }
}

void startNext();
void sendOne(int index, int attempt);

void handleTtsDone(QNetworkReply *reply, int index, int attempt) {
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray data = reply->readAll();
    const QNetworkReply::NetworkError err = reply->error();
    const QByteArray durationHeader = reply->rawHeader("x-duration");
    reply->deleteLater();
    --gActive;

    Clip &c = gClips[index];
    if (err == QNetworkReply::NoError && status == 200 && data.size() > 44 &&
        data.left(4) == "RIFF" && data.mid(8, 4) == "WAVE") {
        QSaveFile f(c.file);
        if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit()) {
            fail(QStringLiteral("保存失败：%1").arg(c.file));
        } else {
            c.bytes = data.size();
            c.duration = durationHeader.toDouble();
            c.existed = false;
            ++gCompleted;
            if (gCompleted % 10 == 0 || gCompleted + gSkipped >= gTotal) {
                std::fprintf(stdout, "[%d/%d] %s %s → %lld 字节（%.2fs）\n", gCompleted + gSkipped,
                             gTotal, qPrintable(c.lang), qPrintable(c.text),
                             static_cast<long long>(c.bytes), c.duration);
                std::fflush(stdout);
            }
        }
    } else if (attempt < 2) {
        const QString why = err == QNetworkReply::NoError ? QStringLiteral("invalid wav")
                                                         : reply->errorString();
        std::fprintf(stderr, "重试 %d/2：%s %s（HTTP %d, %s）\n", attempt + 1,
                     qPrintable(c.lang), qPrintable(c.text), status, qPrintable(why));
        std::fflush(stderr);
        QTimer::singleShot(700 * (attempt + 1), gLoop, [index, attempt]() {
            ++gActive;
            sendOne(index, attempt + 1);
        });
        return;
    } else {
        fail(QStringLiteral("合成失败：%1 %2（HTTP %3，%4）")
                 .arg(c.lang, c.text)
                 .arg(status)
                 .arg(err == QNetworkReply::NoError ? QStringLiteral("invalid wav") : reply->errorString()));
    }

    startNext();
    maybeFinish();
}

void sendOne(int index, int attempt) {
    const Clip &c = gClips[index];
    QJsonObject payload;
    payload.insert(QStringLiteral("text"), c.text);
    payload.insert(QStringLiteral("voice"), c.voice);
    payload.insert(QStringLiteral("speed"), 1.0);
    payload.insert(QStringLiteral("lang"), c.lang);
    payload.insert(QStringLiteral("cache"), true);
    const QByteArray body = QJsonDocument(payload).toJson(QJsonDocument::Compact);

    QNetworkRequest req(QUrl(gBaseUrl + QStringLiteral("/tts")));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setRawHeader("Accept", "audio/wav");
    req.setTransferTimeout(120000);
    QNetworkReply *reply = gNet->post(req, body);
    QObject::connect(reply, &QNetworkReply::finished, gLoop,
                     [reply, index, attempt]() { handleTtsDone(reply, index, attempt); });
}

void startNext() {
    while (gActive < gConcurrency && gNext < gClips.size()) {
        const int idx = gNext++;
        ++gActive;
        sendOne(idx, 0);
    }
    maybeFinish();
}

bool parseJsonReply(QNetworkReply *reply, QJsonDocument *docOut, QString *errOut) {
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray body = reply->readAll();
    if (reply->error() != QNetworkReply::NoError || status != 200) {
        if (errOut) *errOut = QStringLiteral("HTTP %1 %2").arg(status).arg(reply->errorString());
        return false;
    }
    QJsonParseError pe;
    *docOut = QJsonDocument::fromJson(body, &pe);
    if (pe.error != QJsonParseError::NoError || !docOut->isObject()) {
        if (errOut) *errOut = QStringLiteral("JSON 解析失败：%1").arg(pe.errorString());
        return false;
    }
    return true;
}

QVector<VoiceInfo> fetchVoices(const QString &baseUrl, QString *error) {
    QNetworkAccessManager net;
    QEventLoop loop;
    QNetworkRequest req(QUrl(baseUrl + QStringLiteral("/voices")));
    req.setTransferTimeout(15000);
    QNetworkReply *reply = net.get(req);
    QJsonDocument doc;
    QString err;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    if (!reply->isFinished()) loop.exec();
    const bool ok = parseJsonReply(reply, &doc, &err);
    reply->deleteLater();
    if (!ok) {
        if (error) *error = err;
        return {};
    }
    QString parseErr;
    const QVector<VoiceInfo> voices = VoiceSelector::parseVoices(doc.toJson(), &parseErr);
    if (voices.isEmpty() && error) *error = parseErr;
    return voices;
}

}  // namespace

int main(int argc, char *argv[]) {
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("yed-prefetch-audio"));
    QCoreApplication::setApplicationVersion(QStringLiteral("1.1.0"));

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("调用 TTS Gateway 预生成英语听写内置离线语音并生成 audio.qrc"));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption gatewayOpt(QStringLiteral("gateway"),
                                        QStringLiteral("TTS Gateway 地址，默认 http://192.168.50.63:8080"),
                                        QStringLiteral("url"), QStringLiteral("http://192.168.50.63:8080"));
    const QCommandLineOption dataOpt(QStringLiteral("data"), QStringLiteral("词库 JSON 路径"),
                                     QStringLiteral("path"), QStringLiteral("data/english_grade4_upper.json"));
    const QCommandLineOption outOpt(QStringLiteral("out"), QStringLiteral("语音输出目录"),
                                    QStringLiteral("dir"), QStringLiteral("resources/audio"));
    const QCommandLineOption qrcOpt(QStringLiteral("qrc"), QStringLiteral("生成的 qrc 路径"),
                                    QStringLiteral("path"), QStringLiteral("audio.qrc"));
    const QCommandLineOption enOpt(QStringLiteral("en-voice"), QStringLiteral("英语音色"),
                                   QStringLiteral("voice"), QStringLiteral("auto"));
    const QCommandLineOption zhOpt(QStringLiteral("zh-voice"), QStringLiteral("中文音色"),
                                   QStringLiteral("voice"), QStringLiteral("auto"));
    const QCommandLineOption concOpt(QStringLiteral("concurrency"), QStringLiteral("并发请求数"),
                                     QStringLiteral("n"), QStringLiteral("4"));
    const QCommandLineOption forceOpt(QStringLiteral("force"), QStringLiteral("强制重新合成已有文件"));
    parser.addOptions({gatewayOpt, dataOpt, outOpt, qrcOpt, enOpt, zhOpt, concOpt, forceOpt});
    parser.process(app);

    gBaseUrl = VoiceSelector::normalizeBaseUrl(parser.value(gatewayOpt));
    if (gBaseUrl.isEmpty()) {
        std::fprintf(stderr, "ERROR: 网关地址无效\n");
        return 2;
    }
    gConcurrency = qBound(1, parser.value(concOpt).toInt(), 8);
    gOutDir = QDir(parser.value(outOpt)).absolutePath();
    const QString dataPath = parser.value(dataOpt);
    const QString qrcPath = parser.value(qrcOpt);
    const bool force = parser.isSet(forceOpt);

    WordBook book;
    QString bookErr;
    if (!book.loadFromFile(dataPath, &bookErr)) {
        std::fprintf(stderr, "ERROR: %s\n", qPrintable(bookErr));
        return 2;
    }

    QString voicesErr;
    QVector<VoiceInfo> voices = fetchVoices(gBaseUrl, &voicesErr);
    if (voices.isEmpty()) {
        std::fprintf(stderr, "ERROR: 无法读取音色列表：%s\n", qPrintable(voicesErr));
        return 3;
    }
    const QString enVoice = VoiceSelector::isAutoVoice(parser.value(enOpt))
                                ? VoiceSelector::pickVoice(voices, QStringLiteral("EN"))
                                : parser.value(enOpt).trimmed();
    const QString zhVoice = VoiceSelector::isAutoVoice(parser.value(zhOpt))
                                ? VoiceSelector::pickVoice(voices, QStringLiteral("ZH"))
                                : parser.value(zhOpt).trimmed();
    if (enVoice.isEmpty() || zhVoice.isEmpty()) {
        std::fprintf(stderr, "ERROR: 没有可用的音色（EN=%s, ZH=%s）\n", qPrintable(enVoice),
                     qPrintable(zhVoice));
        return 4;
    }
    std::printf("网关：%s\n英语音色：%s\n中文音色：%s\n输出目录：%s\n", qPrintable(gBaseUrl),
                qPrintable(enVoice), qPrintable(zhVoice), qPrintable(gOutDir));
    std::fflush(stdout);

    QDir().mkpath(gOutDir);
    QHash<QString, int> clipByKey;
    for (const Unit &u : book.units) {
        for (const Word &w : u.words) {
            for (int li = 0; li < 2; ++li) {
                Clip c;
                c.lang = li == 0 ? QStringLiteral("EN") : QStringLiteral("ZH");
                c.text = li == 0 ? w.spokenEn() : w.spokenZh();
                c.voice = li == 0 ? enVoice : zhVoice;
                const QString k = c.lang + QLatin1Char('|') + c.voice + QLatin1Char('|') + c.text;
                const auto it = clipByKey.find(k);
                if (it != clipByKey.end()) {
                    gClips[*it].wordIndexes.push_back(w.index);
                    continue;
                }
                c.fileName = hashFileName(c);
                c.resource = QStringLiteral("audio/") + c.fileName;
                c.file = QDir(gOutDir).filePath(c.fileName);
                c.wordIndexes.push_back(w.index);
                clipByKey.insert(k, gClips.size());
                gClips.push_back(c);
            }
        }
    }

    gTotal = gClips.size();
    int pending = 0;
    for (Clip &c : gClips) {
        if (!force && looksLikeWavFile(c.file)) {
            c.bytes = QFileInfo(c.file).size();
            c.existed = true;
            ++gSkipped;
        } else {
            ++pending;
        }
    }
    std::printf("词条 %d 个，去重后语音 %d 段（已有 %d 段，待合成 %d 段，并发 %d）\n",
                book.totalWords(), gTotal, gSkipped, pending, gConcurrency);
    std::fflush(stdout);

    // 把需要合成的片段移到前面，避免并发队列被已有片段占满
    QVector<Clip> ordered;
    ordered.reserve(gClips.size());
    for (const Clip &c : gClips) if (!c.existed) ordered.push_back(c);
    for (const Clip &c : gClips) if (c.existed) ordered.push_back(c);
    gClips = ordered;

    gNet = new QNetworkAccessManager(&app);
    QEventLoop loop;
    gLoop = &loop;
    startNext();
    if (gActive > 0) loop.exec();

    if (gFailures > 0) {
        std::fprintf(stderr, "ERROR: %d 段语音合成失败，未写入 manifest/qrc\n", gFailures);
        return 5;
    }

    // 校验全部文件
    for (const Clip &c : gClips) {
        if (!looksLikeWavFile(c.file)) {
            std::fprintf(stderr, "ERROR: 音频文件无效：%s\n", qPrintable(c.file));
            return 6;
        }
    }

    // 断点续跑时已有文件会被排到后面，写 manifest 前按词条顺序重新排序
    std::sort(gClips.begin(), gClips.end(), [](const Clip &a, const Clip &b) {
        const int ai = a.wordIndexes.value(0);
        const int bi = b.wordIndexes.value(0);
        if (ai != bi) return ai < bi;
        return a.lang < b.lang;
    });

    QJsonArray clipArr;
    for (const Clip &c : gClips) {
        QJsonObject o;
        o.insert(QStringLiteral("lang"), c.lang);
        o.insert(QStringLiteral("text"), c.text);
        o.insert(QStringLiteral("voice"), c.voice);
        o.insert(QStringLiteral("file"), c.resource);
        o.insert(QStringLiteral("bytes"), c.bytes);
        if (c.duration > 0.0) o.insert(QStringLiteral("duration"), c.duration);
        QJsonArray idx;
        for (int i : c.wordIndexes) idx.append(i);
        o.insert(QStringLiteral("word_indexes"), idx);
        clipArr.append(o);
    }

    QJsonObject voicesObj;
    voicesObj.insert(QStringLiteral("EN"), enVoice);
    voicesObj.insert(QStringLiteral("ZH"), zhVoice);
    QJsonObject manifest;
    manifest.insert(QStringLiteral("version"), 1);
    manifest.insert(QStringLiteral("generated_at"),
                    QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    manifest.insert(QStringLiteral("source_title"), book.title);
    manifest.insert(QStringLiteral("word_count"), book.totalWords());
    manifest.insert(QStringLiteral("clip_count"), int(gClips.size()));
    manifest.insert(QStringLiteral("voices"), voicesObj);
    manifest.insert(QStringLiteral("speed"), 1.0);
    manifest.insert(QStringLiteral("clips"), clipArr);

    const QString manifestPath = QDir(gOutDir).filePath(QStringLiteral("manifest.json"));
    {
        QSaveFile f(manifestPath);
        if (!f.open(QIODevice::WriteOnly)) {
            std::fprintf(stderr, "ERROR: 无法写入 %s\n", qPrintable(manifestPath));
            return 7;
        }
        f.write(QJsonDocument(manifest).toJson(QJsonDocument::Indented));
        if (!f.commit()) {
            std::fprintf(stderr, "ERROR: 保存 manifest 失败\n");
            return 7;
        }
    }

    // 生成 audio.qrc
    {
        const QDir qrcDir(QFileInfo(qrcPath).absolutePath());
        QFile qrc(qrcPath);
        if (!qrc.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            std::fprintf(stderr, "ERROR: 无法写入 %s\n", qPrintable(qrcPath));
            return 7;
        }
        QByteArray out;
        out += "<RCC>\n    <qresource prefix=\"/\">\n";
        auto addEntry = [&](const QString &alias, const QString &absPath) {
            const QString rel = qrcDir.relativeFilePath(absPath);
            out += "        <file alias=\"" + alias.toUtf8() + "\">" + rel.toUtf8() + "</file>\n";
        };
        addEntry(QStringLiteral("audio/manifest.json"), manifestPath);
        for (const Clip &c : gClips) addEntry(c.resource, c.file);
        out += "    </qresource>\n</RCC>\n";
        qrc.write(out);
        qrc.close();
    }

    std::printf("完成：%d 段语音（本次合成 %d，复用 %d），manifest：%s，qrc：%s\n", gTotal,
                gCompleted, gSkipped, qPrintable(manifestPath), qPrintable(qrcPath));
    return 0;
}