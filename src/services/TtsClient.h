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

    // true：即使使用内置同款音色也不直接播放打包录音，而是优先使用 TTS Gateway
    // 重新生成的语音（保存在 cacheDir 中，之后可离线复播；网关失败时再回退内置录音）。
    void setGatewayFirst(bool enabled) { gatewayFirst_ = enabled; }
    bool gatewayFirst() const { return gatewayFirst_; }

    // 依次尝试保存的地址 → NAS 注册页 /api/services.php → 本机/局域网候选地址的 /health，
    // 找到第一个可用的网关。registryUrl 可为空，此时跳过注册页。
    void discoverGateway(const QString &savedUrl, const QString &registryUrl = QString());
    void fetchVoices();
    // forceGateway 为 true 时忽略内置录音与本地缓存，强制向网关重新请求并覆盖缓存；
    // 失败时直接报告错误（不回退内置录音），用于设置里的「重新生成语音」。
    void synthesize(const QString &text, const QString &voice, const QString &lang,
                    const QString &requestId, bool forceGateway = false);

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
    bool gatewayFirst_ = false;
    QHash<QString, QStringList> pendingByPath_;  // 同一缓存 key 的在途请求合并
};

}  // namespace yed