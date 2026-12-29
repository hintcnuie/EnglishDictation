#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>

namespace yed {

struct VoiceInfo {
    QString id;
    QString desc;
    QString engine;
    bool enabled = true;
};

class VoiceSelector {
public:
    // 解析 TTS Gateway GET /voices 的返回（支持 {"voices":[...]} 和直接数组）。
    static QVector<VoiceInfo> parseVoices(const QByteArray &json, QString *error = nullptr);

    // 自动挑选：跳过 mock/demo/disabled；英语优先名字带 english 再带 tingli，中文优先带 tingli 再带 english。
    static QString pickVoice(const QVector<VoiceInfo> &voices, const QString &lang);
    static int scoreVoice(const QString &id, const QString &lang);

    static bool isAutoVoice(const QString &voice);
    static QString autoLabel();

    // 尝试连接的网关地址顺序（保存过的优先，其后本机 8080/8081 和家庭局域网常见地址）。
    static QStringList candidateUrls(const QString &savedUrl);
    static QString normalizeBaseUrl(const QString &raw);

    // NAS 服务注册页（默认 http://192.168.50.60，接口 /api/services.php）。
    static QString defaultRegistryUrl();
    static QString normalizeRegistryUrl(const QString &raw);
    static QString registryEndpoint(const QString &raw);
    // 解析 /api/services.php 返回的 JSON，提取在线 TTS Gateway 地址。
    static QStringList parseRegistryGateways(const QByteArray &json);
};

}  // namespace yed