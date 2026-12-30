#include "TtsClient.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

#include "core/BundledAudio.h"

namespace yed {

TtsClient::TtsClient(QObject *parent)
    : QObject(parent),
      net_(new QNetworkAccessManager(this)),
      cacheDir_(qEnvironmentVariable(
          "YED_CACHE_DIR",
          QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) +
              QStringLiteral("/tts-cache"))) {}

TtsClient::~TtsClient() = default;

void TtsClient::setBaseUrl(const QString &url) {
    baseUrl_ = VoiceSelector::normalizeBaseUrl(url);
}

void TtsClient::setCacheDir(const QString &dir) {
    cacheDir_ = dir;
}

void TtsClient::cacheDirEnsure() {
    if (!cacheDir_.isEmpty()) QDir().mkpath(cacheDir_);
}

bool TtsClient::looksLikeWav(const QByteArray &data) {
    return data.size() >= 12 && data.left(4) == "RIFF" && data.mid(8, 4) == "WAVE";
}

QString TtsClient::errorFromReply(QNetworkReply *reply, const QByteArray &body) {
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (!body.isEmpty()) {
        const QJsonDocument doc = QJsonDocument::fromJson(body);
        if (doc.isObject()) {
            const QJsonObject o = doc.object();
            QString detail = o.value(QStringLiteral("detail")).toString();
            if (detail.isEmpty()) detail = o.value(QStringLiteral("message")).toString();
            if (detail.isEmpty()) detail = o.value(QStringLiteral("error")).toString();
            if (!detail.isEmpty()) {
                return status > 0 ? QStringLiteral("HTTP %1：%2").arg(status).arg(detail) : detail;
            }
        }
        const QString text = QString::fromUtf8(body).trimmed();
        if (!text.isEmpty() && text.size() <= 180) {
            return status > 0 ? QStringLiteral("HTTP %1：%2").arg(status).arg(text) : text;
        }
    }
    if (status > 0) return QStringLiteral("HTTP %1").arg(status);
    return reply->errorString();
}

QString TtsClient::cacheFileForKey(const QString &text, const QString &voice,
                                   const QString &lang) const {
    const QString key = QStringLiteral("v1|%1|%2|%3|1.0").arg(lang, voice, text);
    const QByteArray hash = QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex();
    return QDir(cacheDir_).filePath(QString::fromLatin1(hash) + QStringLiteral(".wav"));
}

void TtsClient::discoverGateway(const QString &savedUrl, const QString &registryUrl) {
    ProbeState state;
    state.saved = savedUrl;
    state.registryUrl = VoiceSelector::normalizeRegistryUrl(registryUrl);
    state.index = 0;
    const QString saved = VoiceSelector::normalizeBaseUrl(savedUrl);
    if (!saved.isEmpty()) state.urls << saved;
    probeNext(state);
}

void TtsClient::fetchRegistryThenProbe(ProbeState state) {
    const QString endpoint = VoiceSelector::registryEndpoint(state.registryUrl);
    if (endpoint.isEmpty()) {
        ProbeState next = state;
        next.registryTried = true;
        probeNext(next);
        return;
    }
    QNetworkRequest req{QUrl(endpoint)};
    req.setTransferTimeout(2500);
    req.setRawHeader("Accept", "application/json");
    QNetworkReply *reply = net_->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, state]() {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const bool ok = reply->error() == QNetworkReply::NoError && status == 200;
        reply->deleteLater();
        ProbeState next = state;
        next.registryTried = true;
        if (ok) {
            const QStringList found = VoiceSelector::parseRegistryGateways(body);
            for (const QString &url : found) {
                if (!next.urls.contains(url)) next.urls << url;
            }
        }
        probeNext(next);
    });
}

void TtsClient::probeNext(ProbeState state) {
    if (state.index < state.urls.size()) {
        const QString url = state.urls.at(state.index);
        QNetworkRequest req(QUrl(url + QStringLiteral("/health")));
        req.setTransferTimeout(1800);
        QNetworkReply *reply = net_->get(req);
        connect(reply, &QNetworkReply::finished, this, [this, reply, state, url]() {
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray body = reply->readAll();
            bool ok = false;
            if (reply->error() == QNetworkReply::NoError && status == 200) {
                const QJsonDocument doc = QJsonDocument::fromJson(body);
                ok = doc.isObject() && doc.object().value(QStringLiteral("ok")).toBool(true);
            }
            reply->deleteLater();
            if (ok) {
                setBaseUrl(url);
                emit gatewayDiscovered(url);
                return;
            }
            ProbeState next = state;
            next.index += 1;
            probeNext(next);
        });
        return;
    }

    // 保存的地址和 NAS 注册页里的地址都试完了，再尝试本机与局域网默认候选
    if (!state.registryTried && !state.registryUrl.isEmpty()) {
        fetchRegistryThenProbe(state);
        return;
    }
    if (!state.defaultsAdded) {
        state.defaultsAdded = true;
        const QStringList defaults = VoiceSelector::candidateUrls(QString());
        for (const QString &u : defaults) {
            if (!state.urls.contains(u)) state.urls << u;
        }
        if (state.index < state.urls.size()) {
            probeNext(state);
            return;
        }
    }
    emit gatewayDiscoveryFailed(state.urls);
}

void TtsClient::fetchVoices() {
    if (baseUrl_.isEmpty()) {
        emit voicesFailed(QStringLiteral("尚未配置 TTS 网关地址"));
        return;
    }
    QNetworkRequest req(QUrl(baseUrl_ + QStringLiteral("/voices")));
    req.setTransferTimeout(6000);
    req.setRawHeader("Accept", "application/json");
    QNetworkReply *reply = net_->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        if (reply->error() != QNetworkReply::NoError || status != 200) {
            const QString msg = errorFromReply(reply, body);
            reply->deleteLater();
            emit voicesFailed(QStringLiteral("无法获取音色列表：%1").arg(msg));
            return;
        }
        reply->deleteLater();
        QString parseError;
        const QVector<VoiceInfo> voices = VoiceSelector::parseVoices(body, &parseError);
        if (voices.isEmpty()) {
            emit voicesFailed(parseError.isEmpty()
                                  ? QStringLiteral("TTS 网关返回的音色列表为空")
                                  : parseError);
            return;
        }
        emit voicesReady(voices);
    });
}

void TtsClient::synthesize(const QString &text, const QString &voice, const QString &lang,
                           const QString &requestId, bool forceGateway) {
    // 1) 内置离线语音优先：默认 English / tingli 音色直接播放打包好的录音，完全不依赖网关。
    //    如果用户开启了“使用 TTS Gateway 重新生成语音”或正在强制重新生成，则跳过这一步。
    const BundledAudio &bundled = BundledAudio::instance();
    const bool skipBundled = gatewayFirst_ || forceGateway;
    if (!skipBundled) {
        const QString bundledExact = bundled.wavFor(text, lang, voice);
        if (!bundledExact.isEmpty()) {
            QTimer::singleShot(0, this, [this, requestId, bundledExact]() {
                emit synthesisReady(requestId, bundledExact);
            });
            return;
        }
    }
    // 任意音色都可回退的内置录音（自定义音色合成失败或离线时兜底）；强制重新生成时不回退。
    const QString bundledFallback =
        forceGateway ? QString() : bundled.wavForAnyVoice(text, lang);

    if (baseUrl_.isEmpty()) {
        if (!bundledFallback.isEmpty()) {
            QTimer::singleShot(0, this, [this, requestId, bundledFallback]() {
                emit synthesisReady(requestId, bundledFallback);
            });
            return;
        }
        QTimer::singleShot(0, this, [this, requestId]() {
            emit synthesisFailed(requestId, QStringLiteral("尚未配置 TTS 网关地址"));
        });
        return;
    }
    if (voice.trimmed().isEmpty()) {
        if (!bundledFallback.isEmpty()) {
            QTimer::singleShot(0, this, [this, requestId, bundledFallback]() {
                emit synthesisReady(requestId, bundledFallback);
            });
            return;
        }
        QTimer::singleShot(0, this, [this, requestId]() {
            emit synthesisFailed(requestId, QStringLiteral("没有可用的语音音色，请在设置里刷新音色"));
        });
        return;
    }

    cacheDirEnsure();
    const QString path = cacheFileForKey(text, voice, lang);
    const QFileInfo fi(path);
    if (!forceGateway && fi.exists() && fi.size() > 44) {
        QFile cached(path);
        if (cached.open(QIODevice::ReadOnly) && looksLikeWav(cached.read(12))) {
            QTimer::singleShot(0, this, [this, requestId, path]() {
                emit synthesisReady(requestId, path);
            });
            return;
        }
    }

    // 同一段文本/音色/语言已经在请求中（例如停顿期间预取，正式朗读又来要同一段）：
    // 合并到同一个 HTTP 请求，避免 TTS 重复合成。
    const auto inflight = pendingByPath_.constFind(path);
    if (inflight != pendingByPath_.constEnd()) {
        pendingByPath_[path].append(requestId);
        return;
    }
    pendingByPath_.insert(path, QStringList{requestId});

    QJsonObject payload;
    payload.insert(QStringLiteral("text"), text);
    payload.insert(QStringLiteral("voice"), voice);
    payload.insert(QStringLiteral("speed"), 1.0);
    payload.insert(QStringLiteral("lang"), lang);
    payload.insert(QStringLiteral("cache"), true);
    const QByteArray body = QJsonDocument(payload).toJson(QJsonDocument::Compact);

    QNetworkRequest req(QUrl(baseUrl_ + QStringLiteral("/tts")));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setRawHeader("Accept", "audio/wav");
    req.setTransferTimeout(60000);
    QNetworkReply *reply = net_->post(req, body);
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, path, bundledFallback]() {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray data = reply->readAll();
        const auto err = reply->error();
        const QString replyError = err != QNetworkReply::NoError || status != 200
                                       ? errorFromReply(reply, data)
                                       : QString();
        reply->deleteLater();
        const QStringList waiting = pendingByPath_.take(path);
        auto failAll = [this, &waiting](const QString &msg) {
            for (const QString &id : waiting) emit synthesisFailed(id, msg);
        };
        auto fallbackAll = [this, &waiting, &bundledFallback]() {
            for (const QString &id : waiting) emit synthesisReady(id, bundledFallback);
        };
        if (err != QNetworkReply::NoError || status != 200) {
            if (!bundledFallback.isEmpty()) {
                fallbackAll();
                return;
            }
            failAll(QStringLiteral("语音合成失败：%1").arg(replyError));
            return;
        }
        if (!looksLikeWav(data) || data.size() <= 44) {
            if (!bundledFallback.isEmpty()) {
                fallbackAll();
                return;
            }
            failAll(QStringLiteral("TTS 网关返回的不是有效的 WAV 音频（%1 字节）").arg(data.size()));
            return;
        }
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit()) {
            failAll(QStringLiteral("无法保存语音缓存：%1").arg(path));
            return;
        }
        for (const QString &id : waiting) emit synthesisReady(id, path);
    });
}

}  // namespace yed