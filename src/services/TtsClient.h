#pragma once

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include "core/VoiceSelector.h"

class QNetworkAccessManager;
class QNetworkReply;

namespace yed {

class TtsClient : public QObject {
    Q_OBJECT
public:
    explicit TtsClient(QObject *parent = nullptr);
    ~TtsClient() override;

    void setBaseUrl(const QString &url);
    QString baseUrl() const { return baseUrl_; }

    void setCacheDir(const QString &dir);
    QString cacheDir() const { return cacheDir_; }

    // 依次尝试保存的地址 → NAS 注册页 /api/services.php → 本机/局域网候选地址的 /health，
    // 找到第一个可用的网关。registryUrl 可为空，此时跳过注册页。
    void discoverGateway(const QString &savedUrl, const QString &registryUrl = QString());
    void fetchVoices();
    void synthesize(const QString &text, const QString &voice, const QString &lang,
                    const QString &requestId);

    QString cacheFileForKey(const QString &text, const QString &voice,
                            const QString &lang) const;

signals:
    void gatewayDiscovered(const QString &url);
    void gatewayDiscoveryFailed(const QStringList &triedUrls);
    void voicesReady(const QVector<yed::VoiceInfo> &voices);
    void voicesFailed(const QString &message);
    void synthesisReady(const QString &requestId, const QString &wavPath);
    void synthesisFailed(const QString &requestId, const QString &message);

private:
    struct ProbeState {
        QStringList urls;
        int index = 0;
        QString saved;
        QString registryUrl;
        bool registryTried = false;
        bool defaultsAdded = false;
    };

    void probeNext(ProbeState state);
    void fetchRegistryThenProbe(ProbeState state);
    void cacheDirEnsure();
    static bool looksLikeWav(const QByteArray &data);
    static QString errorFromReply(QNetworkReply *reply, const QByteArray &body);

    QNetworkAccessManager *net_ = nullptr;
    QString baseUrl_;
    QString cacheDir_;
    QHash<QString, QStringList> pendingByPath_;  // 同一缓存 key 的在途请求合并
};

}  // namespace yed