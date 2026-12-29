#pragma once

#include <QDialog>
#include <QVector>

#include "core/VoiceSelector.h"

class QComboBox;
class QLabel;
class QLineEdit;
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

private:
    void populateVoices(const QVector<VoiceInfo> &voices);
    void setBusy(bool busy);
    void setStatus(const QString &text, const QString &kind);
    void updateAutoPreview();
    void startProbe(const QString &url);
    void acceptFromUi();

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
    QVector<VoiceInfo> voices_;
    QString initialEn_;
    QString initialZh_;
};

}  // namespace yed