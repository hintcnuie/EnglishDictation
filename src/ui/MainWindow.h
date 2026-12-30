#pragma once

#include <QMainWindow>
#include <QVector>

#include "core/DictationData.h"
#include "core/VoiceSelector.h"

class QFrame;
class QSettings;
class QGridLayout;
class QLabel;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QVBoxLayout;
class QWidget;

namespace yed {

class AudioPlayer;
class DictationController;
class TtsClient;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(const QString &settingsFilePath = QString(), QWidget *parent = nullptr);
    ~MainWindow() override;

    void selectUnit(int index);
    int currentUnitIndex() const { return currentUnitIndex_; }

private:
    void setupUi();
    QWidget *buildHeader();
    QWidget *buildBody();
    QWidget *buildUnitPanel();
    QWidget *buildRightPanel();
    QWidget *buildDictationCard();
    QWidget *buildWordSection();
    void buildUnitCards();
    void rebuildWordGrid();
    void applyUnitSelectionStyles();
    void updateWordActiveState();

    void openSettings();
    void refreshGateway();
    void resolveVoices();
    bool canStartDictation() const;
    void updateGatewayUi();
    void setDictationEnabled(bool enabled);
    void refreshUiState();
    void updateCountdown(int secondsLeft);
    void showErrorDialog(const QString &message);
    void startAutoForCurrentUnit();

    WordBook book_;
    QSettings *settings_ = nullptr;

    TtsClient *tts_ = nullptr;
    AudioPlayer *audio_ = nullptr;
    DictationController *ctrl_ = nullptr;

    QVector<VoiceInfo> voices_;
    QString gatewayUrl_;
    QString registryUrl_;
    QString enVoiceSetting_ = QStringLiteral("auto");
    QString zhVoiceSetting_ = QStringLiteral("auto");
    QString resolvedEn_;
    QString resolvedZh_;
    bool gatewayConnected_ = false;
    bool gatewayRegenerate_ = false;
    bool voicesLoading_ = false;
    bool dictationEnabled_ = false;
    QString bannerMessage_;
    int currentUnitIndex_ = -1;
    bool lastFinishedWasAuto_ = true;

    QLabel *appSubtitle_ = nullptr;
    QPushButton *statusPill_ = nullptr;
    QPushButton *settingsBtn_ = nullptr;
    QFrame *banner_ = nullptr;
    QLabel *bannerLabel_ = nullptr;
    QPushButton *bannerSettingsBtn_ = nullptr;

    QWidget *unitContainer_ = nullptr;
    QVBoxLayout *unitListLayout_ = nullptr;
    QVector<QFrame *> unitCards_;
    QVector<QPushButton *> unitAutoBtns_;

    QLabel *modePill_ = nullptr;
    QLabel *positionLabel_ = nullptr;
    QLabel *phaseLabel_ = nullptr;
    QLabel *phaseHint_ = nullptr;
    QLabel *rightBigLabel_ = nullptr;
    QLabel *rightSmallLabel_ = nullptr;
    QProgressBar *progressBar_ = nullptr;
    QPushButton *pauseBtn_ = nullptr;
    QPushButton *repeatBtn_ = nullptr;
    QPushButton *stopBtn_ = nullptr;
    QSpinBox *pauseSpin_ = nullptr;

    QLabel *unitHeading_ = nullptr;
    QLabel *unitCountLabel_ = nullptr;
    QLabel *wordHintLabel_ = nullptr;
    QScrollArea *wordScroll_ = nullptr;
    QWidget *wordContainer_ = nullptr;
    QGridLayout *wordGrid_ = nullptr;
    QVector<QPushButton *> wordBtns_;
};

}  // namespace yed