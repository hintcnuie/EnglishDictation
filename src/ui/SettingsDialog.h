#pragma once

#include <QDialog>
#include <QVector>

#include "core/VoiceSelector.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;

namespace yed {

class TtsClient;

class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    SettingsDialog(const QString &gatewayUrl, const QString &registryUrl,
                   const QVector<VoiceInfo> &voices, const QString &enVoice,
                   const QString &zhVoice, QWidget *parent = nullptr);

    QString gatewayUrl() const;
    QString registryUrl() const;
    QString englishVoice() const;
    QString chineseVoice() const;

    // 是否启用“使用 TTS Gateway 重新生成语音”（不直接播放内置录音，优先播放重新生成的缓存）。
    void setGatewayRegenerateEnabled(bool enabled);
    bool gatewayRegenerateEnabled() const;

protected:
    void reject() override;

private:
    void populateVoices(const QVector<VoiceInfo> &voices);
    void setBusy(bool busy);
    void setStatus(const QString &text, const QString &kind);
    void updateAutoPreview();
    void startProbe(const QString &url);
    void acceptFromUi();
    void startRegeneration();
    void stopRegeneration();
    void requestNextRegenClip();
    void finishRegeneration(bool ok, const QString &message);
    void setRegenStatus(const QString &text, const QString &kind);
    void updateRegenUi();

    TtsClient *probe_ = nullptr;
    QLineEdit *registryEdit_ = nullptr;
    QLineEdit *urlEdit_ = nullptr;
    QPushButton *discoverBtn_ = nullptr;
    QPushButton *refreshBtn_ = nullptr;
    QLabel *statusLabel_ = nullptr;
    QComboBox *enCombo_ = nullptr;
    QComboBox *zhCombo_ = nullptr;
    QLabel *autoPreview_ = nullptr;
    QPushButton *saveBtn_ = nullptr;
    QPushButton *cancelBtn_ = nullptr;
    QCheckBox *gatewayRegenCheck_ = nullptr;
    QPushButton *regenBtn_ = nullptr;
    QProgressBar *regenProgress_ = nullptr;
    QLabel *regenStatus_ = nullptr;
    QVector<VoiceInfo> voices_;
    QString initialEn_;
    QString initialZh_;

    bool regenerating_ = false;
    int regenTotal_ = 0;
    int regenIndex_ = 0;
    int regenDone_ = 0;
    int regenRunId_ = 0;
    QString regenExpectedId_;
    QString regenEnVoice_;
    QString regenZhVoice_;
};

}  // namespace yed