#include "MainWindow.h"

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QStyle>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <functional>

#include "core/BundledAudio.h"
#include "core/DictationSequence.h"
#include "services/AudioPlayer.h"
#include "services/DictationController.h"
#include "services/TtsClient.h"
#include "SettingsDialog.h"

namespace yed {
namespace {

void repolish(QWidget *w) {
    if (!w) return;
    w->style()->unpolish(w);
    w->style()->polish(w);
    w->update();
}

class ClickableFrame : public QFrame {
public:
    explicit ClickableFrame(QWidget *parent = nullptr) : QFrame(parent) {
        setCursor(Qt::PointingHandCursor);
    }
    std::function<void()> onClick;

protected:
    void mouseReleaseEvent(QMouseEvent *e) override {
        if (e->button() == Qt::LeftButton && rect().contains(e->pos())) {
            if (onClick) onClick();
            e->accept();
            return;
        }
        QFrame::mouseReleaseEvent(e);
    }
};

}  // namespace

MainWindow::MainWindow(const QString &settingsFilePath, QWidget *parent)
    : QMainWindow(parent) {
    if (settingsFilePath.isEmpty()) {
        settings_ = new QSettings(QStringLiteral("hintcnuie"), QStringLiteral("EnglishDictation"), this);
    } else {
        settings_ = new QSettings(settingsFilePath, QSettings::IniFormat, this);
    }
    setWindowTitle(QStringLiteral("英语听写 · 四年级上册"));
    resize(1240, 840);
    setMinimumSize(1120, 720);

    QString loadError;
    const bool loaded = book_.loadFromFile(QStringLiteral(":/data/english_grade4_upper.json"), &loadError);
    setupUi();
    if (!loaded || book_.units.isEmpty()) {
        QMessageBox::critical(this, QStringLiteral("词库加载失败"),
                              loadError.isEmpty() ? QStringLiteral("无法读取内置英语词库")
                                                  : loadError);
    }

    tts_ = new TtsClient(this);
    audio_ = new AudioPlayer(this);
    ctrl_ = new DictationController(tts_, audio_, this);

    connect(ctrl_, &DictationController::stateChanged, this, &MainWindow::refreshUiState);
    connect(ctrl_, &DictationController::pausedChanged, this, [this](bool) { refreshUiState(); });
    connect(ctrl_, &DictationController::pauseTick, this, &MainWindow::updateCountdown);
    connect(ctrl_, &DictationController::errorOccurred, this, &MainWindow::showErrorDialog);
    connect(ctrl_, &DictationController::finished, this, [this](bool autoMode) {
        lastFinishedWasAuto_ = autoMode;
        refreshUiState();
    });

    connect(tts_, &TtsClient::gatewayDiscovered, this, [this](const QString &url) {
        gatewayUrl_ = url;
        settings_->setValue(QStringLiteral("gatewayUrl"), url);
        settings_->sync();
        gatewayConnected_ = true;
        voicesLoading_ = true;
        updateGatewayUi();
        tts_->fetchVoices();
    });
    connect(tts_, &TtsClient::gatewayDiscoveryFailed, this, [this](const QStringList &) {
        gatewayConnected_ = false;
        voicesLoading_ = false;
        voices_.clear();
        resolveVoices();
        dictationEnabled_ = canStartDictation();
        bannerMessage_ = dictationEnabled_
                             ? QString()
                             : QStringLiteral(
                                   "没有找到 TTS 网关，也没有可用的内置语音。请先启动局域网里的 TTS "
                                   "Gateway，再点击「打开设置」查找或填写地址。");
        updateGatewayUi();
        refreshUiState();
    });
    connect(tts_, &TtsClient::voicesReady, this, [this](const QVector<VoiceInfo> &voices) {
        voices_ = voices;
        voicesLoading_ = false;
        gatewayConnected_ = true;
        resolveVoices();
        dictationEnabled_ = canStartDictation();
        bannerMessage_.clear();
        updateGatewayUi();
        refreshUiState();
    });
    connect(tts_, &TtsClient::voicesFailed, this, [this](const QString &msg) {
        voicesLoading_ = false;
        gatewayConnected_ = false;
        voices_.clear();
        resolveVoices();
        dictationEnabled_ = canStartDictation();
        bannerMessage_ = dictationEnabled_
                             ? QString()
                             : QStringLiteral("音色读取失败：%1").arg(msg);
        updateGatewayUi();
        refreshUiState();
    });

    gatewayUrl_ = settings_->value(QStringLiteral("gatewayUrl")).toString();
    registryUrl_ = settings_->value(QStringLiteral("registryUrl"),
                                    VoiceSelector::defaultRegistryUrl())
                       .toString();
    enVoiceSetting_ = settings_->value(QStringLiteral("englishVoice"), QStringLiteral("auto")).toString();
    zhVoiceSetting_ = settings_->value(QStringLiteral("chineseVoice"), QStringLiteral("auto")).toString();
    gatewayRegenerate_ = settings_->value(QStringLiteral("gatewayRegenerate"), false).toBool();
    tts_->setGatewayFirst(gatewayRegenerate_);
    const int pauseSec = std::clamp(settings_->value(QStringLiteral("pauseSeconds"), 15).toInt(),
                                    pauseSpin_->minimum(), pauseSpin_->maximum());
    if (pauseSpin_->value() != pauseSec) pauseSpin_->setValue(pauseSec);
    ctrl_->setPauseSeconds(pauseSpin_->value());
    const int savedUnit = settings_->value(QStringLiteral("selectedUnit"), 0).toInt();
    if (!book_.units.isEmpty()) {
        selectUnit(std::clamp(savedUnit, 0, int(book_.units.size()) - 1));
    }
    refreshGateway();
}

MainWindow::~MainWindow() = default;

void MainWindow::setupUi() {
    auto *root = new QWidget(this);
    root->setObjectName(QStringLiteral("root"));
    setCentralWidget(root);

    auto *v = new QVBoxLayout(root);
    v->setContentsMargins(24, 18, 24, 20);
    v->setSpacing(12);
    v->addWidget(buildHeader());

    banner_ = new QFrame(root);
    banner_->setObjectName(QStringLiteral("banner"));
    auto *bl = new QHBoxLayout(banner_);
    bl->setContentsMargins(16, 9, 12, 9);
    bl->setSpacing(10);
    bannerLabel_ = new QLabel(banner_);
    bannerLabel_->setObjectName(QStringLiteral("bannerText"));
    bannerLabel_->setWordWrap(true);
    bannerSettingsBtn_ = new QPushButton(QStringLiteral("打开设置"), banner_);
    bannerSettingsBtn_->setObjectName(QStringLiteral("bannerBtn"));
    bannerSettingsBtn_->setCursor(Qt::PointingHandCursor);
    bl->addWidget(bannerLabel_, 1);
    bl->addWidget(bannerSettingsBtn_, 0, Qt::AlignVCenter);
    banner_->setVisible(false);
    connect(bannerSettingsBtn_, &QPushButton::clicked, this, &MainWindow::openSettings);
    v->addWidget(banner_);

    v->addWidget(buildBody(), 1);
}

QWidget *MainWindow::buildHeader() {
    auto *header = new QWidget(this);
    header->setObjectName(QStringLiteral("header"));
    auto *h = new QHBoxLayout(header);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(12);

    auto *logo = new QLabel(QStringLiteral("Aa"), header);
    logo->setObjectName(QStringLiteral("logoBadge"));
    logo->setAlignment(Qt::AlignCenter);
    logo->setFixedSize(48, 48);
    h->addWidget(logo);

    auto *titleCol = new QVBoxLayout();
    titleCol->setContentsMargins(0, 0, 0, 0);
    titleCol->setSpacing(2);
    auto *title = new QLabel(QStringLiteral("英语听写"), header);
    title->setObjectName(QStringLiteral("appTitle"));
    appSubtitle_ = new QLabel(
        QStringLiteral("人教PEP · 四年级上册 · %1 个单元 · %2 个单词（与默写纸一致）")
            .arg(book_.units.size())
            .arg(book_.totalWords()),
        header);
    appSubtitle_->setObjectName(QStringLiteral("appSubtitle"));
    titleCol->addWidget(title);
    titleCol->addWidget(appSubtitle_);
    h->addLayout(titleCol);
    h->addStretch(1);

    statusPill_ = new QPushButton(QStringLiteral("● 正在连接 TTS 网关…"), header);
    statusPill_->setObjectName(QStringLiteral("statusPill"));
    statusPill_->setProperty("state", QStringLiteral("warn"));
    statusPill_->setCursor(Qt::PointingHandCursor);
    statusPill_->setFlat(true);
    statusPill_->setFocusPolicy(Qt::NoFocus);
    connect(statusPill_, &QPushButton::clicked, this, &MainWindow::openSettings);
    h->addWidget(statusPill_);

    settingsBtn_ = new QPushButton(QStringLiteral("⚙ 设置"), header);
    settingsBtn_->setObjectName(QStringLiteral("secondaryBtn"));
    settingsBtn_->setCursor(Qt::PointingHandCursor);
    connect(settingsBtn_, &QPushButton::clicked, this, &MainWindow::openSettings);
    h->addWidget(settingsBtn_);
    return header;
}

QWidget *MainWindow::buildBody() {
    auto *body = new QWidget(this);
    body->setObjectName(QStringLiteral("body"));
    auto *h = new QHBoxLayout(body);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(16);
    h->addWidget(buildUnitPanel(), 0);
    h->addWidget(buildRightPanel(), 1);
    return body;
}

QWidget *MainWindow::buildUnitPanel() {
    auto *panel = new QFrame(this);
    panel->setObjectName(QStringLiteral("panel"));
    panel->setFixedWidth(364);
    auto *v = new QVBoxLayout(panel);
    v->setContentsMargins(16, 16, 16, 16);
    v->setSpacing(10);

    auto *title = new QLabel(QStringLiteral("选择单元"), panel);
    title->setObjectName(QStringLiteral("sectionTitle"));
    v->addWidget(title);

    auto *hint = new QLabel(QStringLiteral("点卡片右边的「听写」按顺序自动播放；点卡片切换词表，点单词可单独听写。"), panel);
    hint->setObjectName(QStringLiteral("hintLabel"));
    hint->setWordWrap(true);
    v->addWidget(hint);

    auto *scroll = new QScrollArea(panel);
    scroll->setObjectName(QStringLiteral("unitScroll"));
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    unitContainer_ = new QWidget(scroll);
    unitContainer_->setObjectName(QStringLiteral("transparentWidget"));
    unitListLayout_ = new QVBoxLayout(unitContainer_);
    unitListLayout_->setContentsMargins(0, 2, 4, 2);
    unitListLayout_->setSpacing(10);
    buildUnitCards();
    scroll->setWidget(unitContainer_);
    v->addWidget(scroll, 1);

    auto *tip = new QFrame(panel);
    tip->setObjectName(QStringLiteral("tipCard"));
    auto *tl = new QVBoxLayout(tip);
    tl->setContentsMargins(12, 10, 12, 10);
    auto *tipText = new QLabel(
        QStringLiteral("听写节奏：英语读 2 遍 → 中文意思读 2 遍 → 停顿（默认 15 秒，可调）→ 下一个单词。"),
        tip);
    tipText->setObjectName(QStringLiteral("tipText"));
    tipText->setWordWrap(true);
    tl->addWidget(tipText);
    v->addWidget(tip);
    return panel;
}

void MainWindow::buildUnitCards() {
    if (!unitListLayout_) return;
    unitCards_.clear();
    unitAutoBtns_.clear();
    for (int i = 0; i < book_.units.size(); ++i) {
        const Unit &u = book_.units.at(i);
        auto *card = new ClickableFrame(unitContainer_);
        card->setObjectName(QStringLiteral("unitCard"));
        card->setProperty("selected", false);
        card->onClick = [this, i]() { selectUnit(i); };

        auto *lay = new QVBoxLayout(card);
        lay->setContentsMargins(12, 9, 12, 9);
        lay->setSpacing(5);

        auto *top = new QHBoxLayout();
        top->setSpacing(8);
        auto *badge = new QLabel(QStringLiteral("UNIT %1").arg(u.no), card);
        badge->setObjectName(QStringLiteral("unitBadge"));
        badge->setAttribute(Qt::WA_TransparentForMouseEvents);
        auto *title = new QLabel(u.title, card);
        title->setObjectName(QStringLiteral("unitTitle"));
        title->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        title->setAttribute(Qt::WA_TransparentForMouseEvents);
        top->addWidget(badge, 0, Qt::AlignVCenter);
        top->addWidget(title, 1, Qt::AlignVCenter);
        lay->addLayout(top);

        auto *bottom = new QHBoxLayout();
        bottom->setSpacing(8);
        auto *count = new QLabel(QStringLiteral("%1 个单词").arg(u.words.size()), card);
        count->setObjectName(QStringLiteral("unitCount"));
        count->setAttribute(Qt::WA_TransparentForMouseEvents);
        auto *autoBtn = new QPushButton(QStringLiteral("▶ 听写"), card);
        autoBtn->setObjectName(QStringLiteral("unitPlayBtn"));
        autoBtn->setCursor(Qt::PointingHandCursor);
        autoBtn->setProperty("unitNo", u.no);
        autoBtn->setFixedHeight(30);
        autoBtn->setMinimumWidth(86);
        connect(autoBtn, &QPushButton::clicked, this, [this, i]() {
            if (!dictationEnabled_) return;
            selectUnit(i);
            startAutoForCurrentUnit();
        });
        bottom->addWidget(count, 0, Qt::AlignVCenter);
        bottom->addStretch(1);
        bottom->addWidget(autoBtn, 0, Qt::AlignVCenter);
        lay->addLayout(bottom);

        unitListLayout_->addWidget(card);
        unitCards_.push_back(card);
        unitAutoBtns_.push_back(autoBtn);
    }
    unitListLayout_->addStretch(1);
}

QWidget *MainWindow::buildRightPanel() {
    auto *right = new QWidget(this);
    right->setObjectName(QStringLiteral("transparentWidget"));
    auto *v = new QVBoxLayout(right);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(14);
    v->addWidget(buildDictationCard());
    v->addWidget(buildWordSection(), 1);
    return right;
}

QWidget *MainWindow::buildDictationCard() {
    auto *card = new QFrame(this);
    card->setObjectName(QStringLiteral("dictationCard"));
    auto *v = new QVBoxLayout(card);
    v->setContentsMargins(22, 16, 22, 16);
    v->setSpacing(8);

    auto *top = new QHBoxLayout();
    top->setSpacing(10);
    modePill_ = new QLabel(QStringLiteral("准备就绪"), card);
    modePill_->setObjectName(QStringLiteral("modePill"));
    modePill_->setProperty("mode", QStringLiteral("idle"));
    positionLabel_ = new QLabel(QStringLiteral("共 0 个单词"), card);
    positionLabel_->setObjectName(QStringLiteral("positionLabel"));
    auto *flow = new QLabel(QStringLiteral("英语 ×2  →  中文意思 ×2  →  停顿"), card);
    flow->setObjectName(QStringLiteral("flowTag"));
    top->addWidget(modePill_);
    top->addWidget(positionLabel_);
    top->addStretch(1);
    top->addWidget(flow);
    v->addLayout(top);

    auto *mid = new QHBoxLayout();
    mid->setSpacing(16);
    auto *left = new QVBoxLayout();
    left->setSpacing(4);
    phaseLabel_ = new QLabel(QStringLiteral("准备开始"), card);
    phaseLabel_->setObjectName(QStringLiteral("phaseLabel"));
    phaseHint_ = new QLabel(QStringLiteral("选择单元后点击「听写」，或点击任意单词单独听写。"), card);
    phaseHint_->setObjectName(QStringLiteral("phaseHint"));
    phaseHint_->setWordWrap(true);
    left->addWidget(phaseLabel_);
    left->addWidget(phaseHint_);
    mid->addLayout(left, 1);

    auto *rightBox = new QWidget(card);
    rightBox->setObjectName(QStringLiteral("countdownBox"));
    rightBox->setFixedWidth(172);
    auto *rl = new QVBoxLayout(rightBox);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->setSpacing(0);
    rightBigLabel_ = new QLabel(QString(), rightBox);
    rightBigLabel_->setObjectName(QStringLiteral("rightBigLabel"));
    rightBigLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    rightSmallLabel_ = new QLabel(QString(), rightBox);
    rightSmallLabel_->setObjectName(QStringLiteral("rightSmallLabel"));
    rightSmallLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    rightSmallLabel_->setWordWrap(true);
    rl->addWidget(rightBigLabel_);
    rl->addWidget(rightSmallLabel_);
    mid->addWidget(rightBox, 0, Qt::AlignVCenter);
    v->addLayout(mid);

    progressBar_ = new QProgressBar(card);
    progressBar_->setObjectName(QStringLiteral("pauseProgress"));
    progressBar_->setTextVisible(false);
    progressBar_->setFixedHeight(10);
    progressBar_->setRange(0, 1000);
    progressBar_->setValue(0);
    progressBar_->setVisible(false);
    v->addWidget(progressBar_);

    auto *controls = new QHBoxLayout();
    controls->setSpacing(8);
    pauseBtn_ = new QPushButton(QStringLiteral("⏸ 暂停"), card);
    pauseBtn_->setObjectName(QStringLiteral("controlBtnPrimary"));
    pauseBtn_->setCursor(Qt::PointingHandCursor);
    repeatBtn_ = new QPushButton(QStringLiteral("↻ 重播本词"), card);
    repeatBtn_->setObjectName(QStringLiteral("controlBtn"));
    repeatBtn_->setCursor(Qt::PointingHandCursor);
    stopBtn_ = new QPushButton(QStringLiteral("■ 停止"), card);
    stopBtn_->setObjectName(QStringLiteral("controlBtn"));
    stopBtn_->setCursor(Qt::PointingHandCursor);
    pauseBtn_->setEnabled(false);
    repeatBtn_->setEnabled(false);
    stopBtn_->setEnabled(false);

    auto *pauseLabel = new QLabel(QStringLiteral("停顿"), card);
    pauseLabel->setObjectName(QStringLiteral("pauseLabel"));
    pauseSpin_ = new QSpinBox(card);
    pauseSpin_->setObjectName(QStringLiteral("pauseSpin"));
    pauseSpin_->setRange(1, 60);
    pauseSpin_->setValue(15);
    pauseSpin_->setSuffix(QStringLiteral(" 秒"));
    pauseSpin_->setFixedWidth(96);
    pauseSpin_->setToolTip(QStringLiteral("每个单词读完后停顿多久；下一词开始生效"));

    controls->addWidget(pauseBtn_);
    controls->addWidget(repeatBtn_);
    controls->addWidget(stopBtn_);
    controls->addStretch(1);
    controls->addWidget(pauseLabel);
    controls->addWidget(pauseSpin_);
    v->addLayout(controls);

    connect(pauseBtn_, &QPushButton::clicked, this, [this]() {
        if (ctrl_) ctrl_->togglePause();
    });
    connect(repeatBtn_, &QPushButton::clicked, this, [this]() {
        if (ctrl_) ctrl_->repeatCurrent();
    });
    connect(stopBtn_, &QPushButton::clicked, this, [this]() {
        if (ctrl_) ctrl_->stop();
    });
    connect(pauseSpin_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int value) {
        if (ctrl_) ctrl_->setPauseSeconds(value);
        settings_->setValue(QStringLiteral("pauseSeconds"), value);
        settings_->sync();
    });
    return card;
}

QWidget *MainWindow::buildWordSection() {
    auto *section = new QWidget(this);
    section->setObjectName(QStringLiteral("transparentWidget"));
    auto *v = new QVBoxLayout(section);
    v->setContentsMargins(2, 0, 0, 0);
    v->setSpacing(8);

    auto *header = new QHBoxLayout();
    header->setSpacing(10);
    unitHeading_ = new QLabel(QStringLiteral("Unit"), section);
    unitHeading_->setObjectName(QStringLiteral("unitHeading"));
    unitCountLabel_ = new QLabel(QString(), section);
    unitCountLabel_->setObjectName(QStringLiteral("unitCountLabel"));
    wordHintLabel_ = new QLabel(QStringLiteral("点击任意单词可单独听写 · 不显示英文答案"), section);
    wordHintLabel_->setObjectName(QStringLiteral("hintLabel"));
    header->addWidget(unitHeading_);
    header->addWidget(unitCountLabel_, 0, Qt::AlignBottom);
    header->addStretch(1);
    header->addWidget(wordHintLabel_, 0, Qt::AlignBottom);
    v->addLayout(header);

    wordScroll_ = new QScrollArea(section);
    wordScroll_->setObjectName(QStringLiteral("wordScroll"));
    wordScroll_->setFrameShape(QFrame::NoFrame);
    wordScroll_->setWidgetResizable(true);
    wordScroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    wordContainer_ = new QWidget(wordScroll_);
    wordContainer_->setObjectName(QStringLiteral("wordContainer"));
    wordGrid_ = new QGridLayout(wordContainer_);
    wordGrid_->setContentsMargins(0, 0, 8, 8);
    wordGrid_->setHorizontalSpacing(10);
    wordGrid_->setVerticalSpacing(10);
    wordGrid_->setColumnStretch(0, 1);
    wordGrid_->setColumnStretch(1, 1);
    wordGrid_->setAlignment(Qt::AlignTop);
    wordScroll_->setWidget(wordContainer_);
    v->addWidget(wordScroll_, 1);
    return section;
}

void MainWindow::rebuildWordGrid() {
    if (!wordGrid_) return;
    while (QLayoutItem *item = wordGrid_->takeAt(0)) {
        if (QWidget *w = item->widget()) {
            w->hide();
            delete w;
        }
        delete item;
    }
    wordBtns_.clear();
    if (currentUnitIndex_ < 0 || currentUnitIndex_ >= book_.units.size()) return;
    const Unit &u = book_.units.at(currentUnitIndex_);
    for (int i = 0; i < u.words.size(); ++i) {
        const Word &w = u.words.at(i);
        auto *btn = new QPushButton(wordContainer_);
        btn->setObjectName(QStringLiteral("wordBtn"));
        btn->setProperty("active", false);
        btn->setProperty("wordPosition", i);
        btn->setProperty("wordIndex", w.index);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setFixedHeight(56);
        btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        btn->setEnabled(dictationEnabled_);
        btn->setToolTip(QStringLiteral("点击听写第 %1 个单词：%2").arg(w.index).arg(w.zh));

        auto *lay = new QHBoxLayout(btn);
        lay->setContentsMargins(12, 0, 14, 0);
        lay->setSpacing(8);
        auto *num = new QLabel(QStringLiteral("%1").arg(w.index, 2, 10, QChar('0')), btn);
        num->setObjectName(QStringLiteral("wordIndexLabel"));
        num->setAlignment(Qt::AlignCenter);
        num->setFixedSize(32, 28);
        num->setAttribute(Qt::WA_TransparentForMouseEvents);
        auto *zh = new QLabel(w.zh, btn);
        zh->setObjectName(QStringLiteral("wordZhLabel"));
        zh->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        zh->setAttribute(Qt::WA_TransparentForMouseEvents);
        auto *play = new QLabel(QStringLiteral("▶"), btn);
        play->setObjectName(QStringLiteral("wordPlayLabel"));
        play->setAttribute(Qt::WA_TransparentForMouseEvents);
        lay->addWidget(num, 0, Qt::AlignVCenter);
        lay->addWidget(zh, 1, Qt::AlignVCenter);
        lay->addWidget(play, 0, Qt::AlignVCenter);

        connect(btn, &QPushButton::clicked, this, [this, i]() {
            if (!dictationEnabled_ || currentUnitIndex_ < 0) return;
            lastFinishedWasAuto_ = false;
            ctrl_->startManual(book_.units.at(currentUnitIndex_), i);
        });
        wordGrid_->addWidget(btn, i / 2, i % 2);
        wordBtns_.push_back(btn);
    }
    updateWordActiveState();
}

void MainWindow::applyUnitSelectionStyles() {
    for (int i = 0; i < unitCards_.size(); ++i) {
        unitCards_[i]->setProperty("selected", i == currentUnitIndex_);
        repolish(unitCards_[i]);
    }
}

void MainWindow::selectUnit(int index) {
    if (index < 0 || index >= book_.units.size()) return;
    if (ctrl_) ctrl_->stop();
    currentUnitIndex_ = index;
    settings_->setValue(QStringLiteral("selectedUnit"), index);
    applyUnitSelectionStyles();
    rebuildWordGrid();
    const Unit &u = book_.units.at(index);
    unitHeading_->setText(u.displayTitle());
    unitCountLabel_->setText(QStringLiteral("%1 个单词").arg(u.words.size()));
    setDictationEnabled(dictationEnabled_);
    refreshUiState();
}

void MainWindow::startAutoForCurrentUnit() {
    if (!dictationEnabled_ || currentUnitIndex_ < 0 || currentUnitIndex_ >= book_.units.size()) return;
    lastFinishedWasAuto_ = true;
    ctrl_->startAuto(book_.units.at(currentUnitIndex_), 0);
}

void MainWindow::openSettings() {
    if (ctrl_ && ctrl_->isActive()) ctrl_->stop();
    SettingsDialog dlg(gatewayUrl_, registryUrl_, voices_, enVoiceSetting_, zhVoiceSetting_, this);
    dlg.setGatewayRegenerateEnabled(gatewayRegenerate_);
    if (dlg.exec() != QDialog::Accepted) return;
    gatewayUrl_ = dlg.gatewayUrl();
    registryUrl_ = dlg.registryUrl();
    enVoiceSetting_ = dlg.englishVoice();
    zhVoiceSetting_ = dlg.chineseVoice();
    gatewayRegenerate_ = dlg.gatewayRegenerateEnabled();
    tts_->setGatewayFirst(gatewayRegenerate_);
    settings_->setValue(QStringLiteral("gatewayUrl"), gatewayUrl_);
    settings_->setValue(QStringLiteral("registryUrl"), registryUrl_);
    settings_->setValue(QStringLiteral("englishVoice"), enVoiceSetting_);
    settings_->setValue(QStringLiteral("chineseVoice"), zhVoiceSetting_);
    settings_->setValue(QStringLiteral("gatewayRegenerate"), gatewayRegenerate_);
    settings_->sync();

    bannerMessage_.clear();
    if (gatewayUrl_.isEmpty()) {
        gatewayConnected_ = false;
        voicesLoading_ = false;
        voices_.clear();
        tts_->setBaseUrl(QString());
        resolveVoices();
        dictationEnabled_ = canStartDictation();
        updateGatewayUi();
        refreshUiState();
        return;
    }
    tts_->setBaseUrl(gatewayUrl_);
    gatewayConnected_ = true;
    voicesLoading_ = true;
    resolveVoices();
    dictationEnabled_ = canStartDictation();
    updateGatewayUi();
    refreshUiState();
    tts_->fetchVoices();
}

void MainWindow::refreshGateway() {
    if (ctrl_ && ctrl_->isActive()) ctrl_->stop();
    voicesLoading_ = true;
    gatewayConnected_ = false;
    voices_.clear();
    bannerMessage_.clear();
    // 内置语音已就绪时立即可用，后台继续探测网关（NAS 注册页 → 候选地址）
    resolveVoices();
    dictationEnabled_ = canStartDictation();
    updateGatewayUi();
    refreshUiState();
    tts_->discoverGateway(gatewayUrl_, registryUrl_);
}

bool MainWindow::canStartDictation() const {
    return !resolvedEn_.isEmpty() && !resolvedZh_.isEmpty();
}

void MainWindow::resolveVoices() {
    const BundledAudio &bundled = BundledAudio::instance();
    auto choose = [this, &bundled](const QString &setting, const QString &lang) -> QString {
        if (!VoiceSelector::isAutoVoice(setting)) {
            for (const VoiceInfo &v : voices_) {
                if (v.id == setting && v.enabled) return v.id;
            }
            if (voices_.isEmpty()) return setting;  // 离线时保留用户设置，播放会回退内置录音
        }
        if (!voices_.isEmpty()) {
            const QString picked = VoiceSelector::pickVoice(voices_, lang);
            if (!picked.isEmpty()) return picked;
        }
        return bundled.bundledVoice(lang);
    };
    resolvedEn_ = choose(enVoiceSetting_, QStringLiteral("EN"));
    resolvedZh_ = choose(zhVoiceSetting_, QStringLiteral("ZH"));
    if (ctrl_) ctrl_->setVoices(resolvedEn_, resolvedZh_);
}

void MainWindow::setDictationEnabled(bool enabled) {
    dictationEnabled_ = enabled;
    for (QPushButton *b : unitAutoBtns_) b->setEnabled(enabled);
    for (QPushButton *b : wordBtns_) {
        b->setEnabled(enabled);
        // 子标签的禁用颜色依赖父按钮的 :disabled 状态，切换后需要重新 polish
        for (QLabel *l : b->findChildren<QLabel *>()) repolish(l);
        repolish(b);
    }
}

void MainWindow::updateGatewayUi() {
    setDictationEnabled(dictationEnabled_);
    const bool bundledReady = BundledAudio::instance().isAvailable();
    QString state;
    QString text;
    if (voicesLoading_ && dictationEnabled_) {
        state = QStringLiteral("ok");
        text = QStringLiteral("● 内置语音已就绪 · 正在查找网关…");
    } else if (voicesLoading_) {
        state = QStringLiteral("warn");
        text = QStringLiteral("● 正在连接 TTS 网关…");
    } else if (gatewayConnected_ && dictationEnabled_) {
        state = QStringLiteral("ok");
        text = QStringLiteral("● TTS 网关已连接");
    } else if (dictationEnabled_) {
        state = QStringLiteral("ok");
        text = QStringLiteral("● 离线语音已就绪");
    } else {
        state = QStringLiteral("bad");
        text = QStringLiteral("● TTS 网关未连接");
    }
    statusPill_->setText(text);
    statusPill_->setProperty("state", state);
    repolish(statusPill_);

    QString tip = gatewayUrl_.isEmpty() ? QStringLiteral("未配置 TTS 网关（使用内置离线语音）")
                                        : gatewayUrl_;
    if (!resolvedEn_.isEmpty()) {
        tip += QStringLiteral("\n英语音色：%1").arg(resolvedEn_);
        tip += QStringLiteral("\n中文音色：%1").arg(resolvedZh_);
    }
    if (gatewayRegenerate_) {
        tip += QStringLiteral("\n语音来源：使用 TTS Gateway 重新生成（本机缓存优先）");
    }
    if (bundledReady) {
        tip += QStringLiteral("\n内置离线语音：%1 段（英语：%2；中文：%3）")
                   .arg(BundledAudio::instance().clipCount())
                   .arg(BundledAudio::instance().bundledVoice(QStringLiteral("EN")),
                        BundledAudio::instance().bundledVoice(QStringLiteral("ZH")));
        if (!gatewayConnected_) tip += QStringLiteral("\n未连接网关时直接播放内置录音");
    }
    tip += QStringLiteral("\n点击打开设置");
    statusPill_->setToolTip(tip);

    const bool showBanner = !voicesLoading_ && !dictationEnabled_ && !bannerMessage_.isEmpty();
    banner_->setVisible(showBanner);
    if (showBanner) bannerLabel_->setText(bannerMessage_);
}

void MainWindow::refreshUiState() {
    if (!ctrl_ || !modePill_) return;
    const bool active = ctrl_->isActive();
    const bool paused = ctrl_->isPaused();
    const bool busy = ctrl_->isBusy();
    const DictationPhase phase = ctrl_->phase();
    const DictationMode mode = ctrl_->mode();
    const int total = ctrl_->queueSize();
    const int pos = ctrl_->currentPos();
    const int selectedTotal = (currentUnitIndex_ >= 0 && currentUnitIndex_ < book_.units.size())
                                  ? book_.units.at(currentUnitIndex_).words.size()
                                  : 0;

    QString pill;
    QString pillMode = QStringLiteral("idle");
    if (active) {
        if (paused) {
            pill = QStringLiteral("已暂停");
            pillMode = QStringLiteral("paused");
        } else if (mode == DictationMode::Auto) {
            pill = QStringLiteral("自动听写中");
            pillMode = QStringLiteral("auto");
        } else {
            pill = QStringLiteral("手动点播");
            pillMode = QStringLiteral("manual");
        }
    } else if (phase == DictationPhase::Finished) {
        pill = QStringLiteral("听写完成 🎉");
        pillMode = QStringLiteral("done");
    } else {
        pill = QStringLiteral("准备就绪");
        pillMode = QStringLiteral("idle");
    }
    modePill_->setText(pill);
    modePill_->setProperty("mode", pillMode);
    repolish(modePill_);

    if (pos >= 0 && total > 0) {
        positionLabel_->setText(QStringLiteral("第 %1 / %2 个").arg(pos + 1).arg(total));
    } else {
        positionLabel_->setText(QStringLiteral("共 %1 个单词").arg(selectedTotal));
    }

    if (active) {
        phaseLabel_->setText(phaseLabel(phase));
        QString hint;
        if (paused) {
            hint = (phase == DictationPhase::Pause)
                       ? QStringLiteral("已暂停倒计时，点击「继续」接着计时。")
                       : QStringLiteral("已暂停，点击「继续」会从本词英语第 1 遍重新开始。");
        } else if (phase == DictationPhase::Pause) {
            hint = (mode == DictationMode::Auto)
                       ? QStringLiteral("把听到的单词写到默写纸上，倒计时结束自动进入下一个。")
                       : QStringLiteral("把听到的单词写到默写纸上，倒计时结束本词点播结束。");
        } else if (busy) {
            hint = QStringLiteral("正在生成语音，请稍等…");
        } else {
            hint = (mode == DictationMode::Auto)
                       ? QStringLiteral("自动听写：英语 ×2 → 中文意思 ×2 → 停顿，再自动下一词。")
                       : QStringLiteral("手动点播：只听当前这个单词，结束后不会自动跳到下一个。");
        }
        phaseHint_->setText(hint);

        if (phase == DictationPhase::Pause) {
            progressBar_->setVisible(true);
            const int totalSec = std::max(1, ctrl_->pauseTotalSeconds());
            const int secs = ctrl_->remainingPauseSeconds();
            const int totalMs = totalSec * 1000;
            rightBigLabel_->setText(QString::number(secs));
            rightSmallLabel_->setText(
                paused ? QStringLiteral("倒计时已暂停")
                       : (mode == DictationMode::Auto ? QStringLiteral("秒后进入下一个单词")
                                                      : QStringLiteral("秒后结束本词")));
            progressBar_->setRange(0, totalMs);
            progressBar_->setValue(std::clamp(secs * 1000, 0, totalMs));
        } else {
            progressBar_->setVisible(false);
            rightBigLabel_->setText(paused ? QStringLiteral("⏸") : (busy ? QStringLiteral("…") : QStringLiteral("🔊")));
            rightSmallLabel_->setText(paused ? QStringLiteral("已暂停")
                                             : (busy ? QStringLiteral("正在合成语音…")
                                                     : QStringLiteral("正在朗读")));
        }
    } else if (phase == DictationPhase::Finished) {
        phaseLabel_->setText(lastFinishedWasAuto_ ? QStringLiteral("🎉 本单元听写完成")
                                                   : QStringLiteral("✅ 本词听写完成"));
        phaseHint_->setText(
            lastFinishedWasAuto_
                ? QStringLiteral("太棒了！可以核对默写纸，或者换个单元继续。")
                : QStringLiteral("可以点击下一个单词继续，或者点击单元上的「听写」自动听写。"));
        rightBigLabel_->setText(QStringLiteral("✓"));
        rightSmallLabel_->setText(QStringLiteral("已完成"));
        progressBar_->setVisible(false);
    } else {
        phaseLabel_->setText(QStringLiteral("准备开始"));
        phaseHint_->setText(
            QStringLiteral("选择左边单元后点击「听写」，会按顺序自动听写；也可以点击任意单词单独听写。"));
        rightBigLabel_->setText(QString());
        rightSmallLabel_->setText(QString());
        progressBar_->setVisible(false);
    }

    pauseBtn_->setEnabled(active);
    repeatBtn_->setEnabled(active);
    stopBtn_->setEnabled(active);
    pauseBtn_->setText(paused ? QStringLiteral("▶ 继续") : QStringLiteral("⏸ 暂停"));

    updateWordActiveState();
}

void MainWindow::updateCountdown(int secondsLeft) {
    if (!ctrl_ || !ctrl_->isActive() || ctrl_->phase() != DictationPhase::Pause) return;
    rightBigLabel_->setText(QString::number(secondsLeft));
    const int totalMs = std::max(1, ctrl_->pauseTotalSeconds() * 1000);
    progressBar_->setRange(0, totalMs);
    progressBar_->setValue(std::clamp(secondsLeft * 1000, 0, totalMs));
}

void MainWindow::updateWordActiveState() {
    if (!ctrl_) return;
    int activeIdx = -1;
    if ((ctrl_->isActive() || ctrl_->isFinished()) && ctrl_->currentPos() >= 0 &&
        currentUnitIndex_ >= 0 && currentUnitIndex_ < book_.units.size() &&
        ctrl_->currentUnitNo() == book_.units.at(currentUnitIndex_).no) {
        activeIdx = ctrl_->currentPos();
    }
    for (int i = 0; i < wordBtns_.size(); ++i) {
        QPushButton *btn = wordBtns_[i];
        const bool active = (i == activeIdx);
        if (btn->property("active").toBool() != active) {
            btn->setProperty("active", active);
            repolish(btn);
        }
        if (active && wordScroll_) {
            wordScroll_->ensureWidgetVisible(btn, 30, 60);
        }
    }
}

void MainWindow::showErrorDialog(const QString &message) {
    QMessageBox::warning(
        this, QStringLiteral("听写提示"),
        message + QStringLiteral("\n\n可以点击右上角「设置」检查 TTS 网关连接和音色。"));
}

}  // namespace yed