#include "SettingsDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QStyle>
#include <QUrl>
#include <QVBoxLayout>

#include "core/BundledAudio.h"
#include "services/TtsClient.h"

namespace yed {

SettingsDialog::SettingsDialog(const QString &gatewayUrl, const QString &registryUrl,
                               const QVector<VoiceInfo> &voices, const QString &enVoice,
                               const QString &zhVoice, QWidget *parent)
    : QDialog(parent), probe_(new TtsClient(this)), initialEn_(enVoice), initialZh_(zhVoice) {
    setWindowTitle(QStringLiteral("语音与网关设置"));
    setModal(true);
    setMinimumWidth(600);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(28, 24, 28, 22);
    root->setSpacing(14);

    auto *title = new QLabel(QStringLiteral("语音与网关设置"), this);
    title->setObjectName(QStringLiteral("dialogTitle"));
    root->addWidget(title);

    auto *desc = new QLabel(
        QStringLiteral("所有单词的英语和中文语音都已提前录制并内置在 App 里，没有 TTS Gateway "
                       "也能正常听写。只有更换音色或需要重新生成语音时，才需要连接 TTS Gateway；"
                       "网关地址可以填写，也可以从 NAS 服务注册页自动发现。"),
        this);
    desc->setObjectName(QStringLiteral("dialogHint"));
    desc->setWordWrap(true);
    root->addWidget(desc);

    auto *form = new QFormLayout();
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(12);

    auto *registryRow = new QHBoxLayout();
    registryRow->setSpacing(8);
    registryEdit_ = new QLineEdit(
        registryUrl.isEmpty() ? VoiceSelector::defaultRegistryUrl() : registryUrl, this);
    registryEdit_->setPlaceholderText(QStringLiteral("http://192.168.50.60"));
    registryEdit_->setClearButtonEnabled(true);
    discoverBtn_ = new QPushButton(QStringLiteral("从 NAS 查找网关"), this);
    discoverBtn_->setObjectName(QStringLiteral("secondaryBtn"));
    registryRow->addWidget(registryEdit_, 1);
    registryRow->addWidget(discoverBtn_);
    form->addRow(QStringLiteral("NAS 服务注册页"), registryRow);

    auto *urlRow = new QHBoxLayout();
    urlRow->setSpacing(8);
    urlEdit_ = new QLineEdit(gatewayUrl, this);
    urlEdit_->setPlaceholderText(QStringLiteral("可留空；例如 http://192.168.50.246:8080"));
    urlEdit_->setClearButtonEnabled(true);
    urlRow->addWidget(urlEdit_, 1);
    form->addRow(QStringLiteral("TTS Gateway 地址"), urlRow);

    statusLabel_ = new QLabel(this);
    statusLabel_->setObjectName(QStringLiteral("dialogStatus"));
    statusLabel_->setWordWrap(true);
    form->addRow(QString(), statusLabel_);

    refreshBtn_ = new QPushButton(QStringLiteral("测试连接并刷新音色"), this);
    refreshBtn_->setObjectName(QStringLiteral("secondaryBtn"));
    form->addRow(QString(), refreshBtn_);

    enCombo_ = new QComboBox(this);
    enCombo_->setObjectName(QStringLiteral("englishVoiceCombo"));
    enCombo_->setMinimumWidth(320);
    zhCombo_ = new QComboBox(this);
    zhCombo_->setObjectName(QStringLiteral("chineseVoiceCombo"));
    zhCombo_->setMinimumWidth(320);
    form->addRow(QStringLiteral("英语朗读音色"), enCombo_);
    form->addRow(QStringLiteral("中文意思音色"), zhCombo_);

    autoPreview_ = new QLabel(this);
    autoPreview_->setObjectName(QStringLiteral("dialogHint"));
    autoPreview_->setWordWrap(true);
    form->addRow(QString(), autoPreview_);

    gatewayRegenCheck_ = new QCheckBox(
        QStringLiteral("使用 TTS Gateway 重新生成语音（不使用内置离线语音）"), this);
    gatewayRegenCheck_->setObjectName(QStringLiteral("gatewayRegenerateCheck"));
    gatewayRegenCheck_->setToolTip(
        QStringLiteral("勾选后，听写时优先使用 TTS Gateway 生成的语音并缓存在本机；之后断网也可复播。"));
    form->addRow(QString(), gatewayRegenCheck_);

    auto *regenRow = new QHBoxLayout();
    regenRow->setSpacing(10);
    regenBtn_ = new QPushButton(QStringLiteral("重新生成全部语音"), this);
    // 与「测试连接并刷新音色」使用同一套 secondaryBtn 样式（含鼠标悬停淡蓝色）。
    regenBtn_->setObjectName(QStringLiteral("secondaryBtn"));
    regenProgress_ = new QProgressBar(this);
    regenProgress_->setObjectName(QStringLiteral("regenerateProgress"));
    regenProgress_->setRange(0, 0);
    regenProgress_->setValue(0);
    regenProgress_->setTextVisible(true);
    regenProgress_->setVisible(false);
    regenRow->addWidget(regenBtn_);
    regenRow->addWidget(regenProgress_, 1);
    form->addRow(QString(), regenRow);

    regenStatus_ = new QLabel(this);
    regenStatus_->setObjectName(QStringLiteral("dialogStatus"));
    regenStatus_->setWordWrap(true);
    regenStatus_->setText(
        QStringLiteral("勾选或点击「重新生成全部语音」后，会用上方选择的网关与音色重新生成 277 段语音，"
                       "并保存在本机；点击「保存并应用」后生效。"));
    form->addRow(QString(), regenStatus_);

    root->addLayout(form);
    root->addStretch(1);

    auto *btnRow = new QHBoxLayout();
    btnRow->addStretch(1);
    cancelBtn_ = new QPushButton(QStringLiteral("取消"), this);
    cancelBtn_->setObjectName(QStringLiteral("secondaryBtn"));
    saveBtn_ = new QPushButton(QStringLiteral("保存并应用"), this);
    saveBtn_->setObjectName(QStringLiteral("primaryBtn"));
    saveBtn_->setDefault(true);
    btnRow->addWidget(cancelBtn_);
    btnRow->addWidget(saveBtn_);
    root->addLayout(btnRow);

    connect(cancelBtn_, &QPushButton::clicked, this, &QDialog::reject);
    connect(saveBtn_, &QPushButton::clicked, this, &SettingsDialog::acceptFromUi);
    connect(discoverBtn_, &QPushButton::clicked, this, [this]() {
        const QString rawRegistry = registryEdit_->text().trimmed();
        const QString registry = VoiceSelector::normalizeRegistryUrl(rawRegistry);
        if (!rawRegistry.isEmpty() && registry.isEmpty()) {
            setStatus(QStringLiteral("✗ NAS 服务注册页地址格式不正确，应类似 http://192.168.50.60"),
                      QStringLiteral("error"));
            registryEdit_->setFocus();
            return;
        }
        if (!registry.isEmpty()) registryEdit_->setText(registry);
        setBusy(true);
        setStatus(QStringLiteral("正在从 NAS 服务注册页查找 TTS Gateway…"), QStringLiteral("info"));
        probe_->discoverGateway(urlEdit_->text(), registry);
    });
    connect(refreshBtn_, &QPushButton::clicked, this, [this]() {
        startProbe(urlEdit_->text());
    });
    connect(urlEdit_, &QLineEdit::returnPressed, this, [this]() {
        startProbe(urlEdit_->text());
    });
    connect(enCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { updateAutoPreview(); });
    connect(zhCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { updateAutoPreview(); });
    connect(probe_, &TtsClient::gatewayDiscovered, this, [this](const QString &url) {
        urlEdit_->setText(url);
        setStatus(QStringLiteral("✓ 已找到网关：%1，正在读取音色…").arg(url), QStringLiteral("ok"));
        probe_->fetchVoices();
    });
    connect(probe_, &TtsClient::gatewayDiscoveryFailed, this, [this](const QStringList &tried) {
        setBusy(false);
        setStatus(QStringLiteral("✗ 没有找到可用的 TTS 网关（已尝试 %1 个地址）。"
                                 "不连接网关也可以继续使用内置离线语音；需要更换音色时请确认网关已启动，"
                                 "或手动填写地址后点击「测试连接并刷新音色」。")
                      .arg(tried.size()),
                  QStringLiteral("error"));
    });
    connect(probe_, &TtsClient::voicesReady, this, [this](const QVector<VoiceInfo> &voices) {
        populateVoices(voices);
        setBusy(false);
        setStatus(QStringLiteral("✓ 已连接，共读取到 %1 个音色").arg(voices.size()),
                  QStringLiteral("ok"));
    });
    connect(probe_, &TtsClient::voicesFailed, this, [this](const QString &msg) {
        setBusy(false);
        setStatus(QStringLiteral("✗ %1").arg(msg), QStringLiteral("error"));
    });
    connect(probe_, &TtsClient::synthesisReady, this, [this](const QString &id, const QString &) {
        if (!regenerating_ || id != regenExpectedId_) return;
        ++regenDone_;
        ++regenIndex_;
        regenProgress_->setValue(regenIndex_);
        regenStatus_->setText(
            QStringLiteral("正在通过 TTS Gateway 重新生成语音：%1 / %2（英语：%3；中文：%4）")
                .arg(regenIndex_)
                .arg(regenTotal_)
                .arg(regenEnVoice_, regenZhVoice_));
        requestNextRegenClip();
    });
    connect(probe_, &TtsClient::synthesisFailed, this,
            [this](const QString &id, const QString &message) {
                if (!regenerating_ || id != regenExpectedId_) return;
                finishRegeneration(false,
                                   QStringLiteral("✗ 重新生成失败（已完成 %1 / %2 段）：%3")
                                       .arg(regenDone_)
                                       .arg(regenTotal_)
                                       .arg(message));
            });
    connect(regenBtn_, &QPushButton::clicked, this, [this]() {
        if (regenerating_) stopRegeneration();
        else startRegeneration();
    });

    if (!gatewayUrl.isEmpty()) urlEdit_->setText(VoiceSelector::normalizeBaseUrl(gatewayUrl));
    if (!voices.isEmpty()) {
        populateVoices(voices);
        setStatus(QStringLiteral("当前已连接，可直接修改，或点击「测试连接并刷新音色」重新读取。"),
                  QStringLiteral("ok"));
    } else if (BundledAudio::instance().isAvailable()) {
        populateVoices({});
        setStatus(QStringLiteral("离线模式：已内置 %1 段语音，可直接开始听写；需要更换音色时再连接网关。")
                      .arg(BundledAudio::instance().clipCount()),
                  QStringLiteral("ok"));
    } else {
        populateVoices({});
        setStatus(QStringLiteral("还没有连接网关。点击「从 NAS 查找网关」或「测试连接并刷新音色」。"),
                  QStringLiteral("info"));
    }
    updateAutoPreview();
}

void SettingsDialog::setStatus(const QString &text, const QString &kind) {
    statusLabel_->setText(text);
    statusLabel_->setProperty("kind", kind);
    statusLabel_->style()->unpolish(statusLabel_);
    statusLabel_->style()->polish(statusLabel_);
}

void SettingsDialog::setBusy(bool busy) {
    discoverBtn_->setEnabled(!busy);
    refreshBtn_->setEnabled(!busy);
    saveBtn_->setEnabled(!busy);
    registryEdit_->setEnabled(!busy);
    urlEdit_->setEnabled(!busy);
    discoverBtn_->setText(busy ? QStringLiteral("查找中…") : QStringLiteral("从 NAS 查找网关"));
    if (enCombo_) enCombo_->setEnabled(!busy);
    if (zhCombo_) zhCombo_->setEnabled(!busy);
    if (gatewayRegenCheck_) gatewayRegenCheck_->setEnabled(!busy);
    if (regenBtn_) regenBtn_->setEnabled(!busy);
    if (cancelBtn_) cancelBtn_->setEnabled(!busy);
}

void SettingsDialog::setGatewayRegenerateEnabled(bool enabled) {
    gatewayRegenCheck_->setChecked(enabled);
}

bool SettingsDialog::gatewayRegenerateEnabled() const {
    return gatewayRegenCheck_->isChecked();
}

void SettingsDialog::reject() {
    if (regenerating_) {
        stopRegeneration();
        return;
    }
    QDialog::reject();
}

void SettingsDialog::setRegenStatus(const QString &text, const QString &kind) {
    regenStatus_->setText(text);
    regenStatus_->setProperty("kind", kind);
    regenStatus_->style()->unpolish(regenStatus_);
    regenStatus_->style()->polish(regenStatus_);
}

void SettingsDialog::updateRegenUi() {
    regenProgress_->setVisible(regenTotal_ > 0);
    regenProgress_->setRange(0, qMax(1, regenTotal_));
    regenProgress_->setValue(regenIndex_);
    regenProgress_->setFormat(QStringLiteral("%v / %m"));
}

void SettingsDialog::startRegeneration() {
    const QString rawUrl = urlEdit_->text().trimmed();
    if (rawUrl.isEmpty()) {
        setRegenStatus(QStringLiteral("✗ 请先填写 TTS Gateway 地址，例如 http://127.0.0.1:8080"),
                       QStringLiteral("error"));
        urlEdit_->setFocus();
        return;
    }
    const QString normalized = VoiceSelector::normalizeBaseUrl(rawUrl);
    if (normalized.isEmpty()) {
        setRegenStatus(QStringLiteral("✗ 网关地址格式不正确，应类似 http://192.168.50.246:8080"),
                       QStringLiteral("error"));
        urlEdit_->setFocus();
        return;
    }
    urlEdit_->setText(normalized);
    probe_->setBaseUrl(normalized);

    auto resolveVoice = [this](const QString &selected, const QString &lang) -> QString {
        if (!VoiceSelector::isAutoVoice(selected) && !selected.isEmpty()) return selected;
        if (!voices_.isEmpty()) {
            const QString picked = VoiceSelector::pickVoice(voices_, lang);
            if (!picked.isEmpty()) return picked;
        }
        return BundledAudio::instance().bundledVoice(lang);
    };
    regenEnVoice_ = resolveVoice(englishVoice(), QStringLiteral("EN"));
    regenZhVoice_ = resolveVoice(chineseVoice(), QStringLiteral("ZH"));
    if (regenEnVoice_.isEmpty() || regenZhVoice_.isEmpty()) {
        setRegenStatus(QStringLiteral("✗ 没有可用的英语或中文音色，请先点击「测试连接并刷新音色」。"),
                       QStringLiteral("error"));
        return;
    }
    const QVector<BundledClip> &clips = BundledAudio::instance().clips();
    if (clips.isEmpty()) {
        setRegenStatus(QStringLiteral("✗ 找不到内置语音清单，无法重新生成。"), QStringLiteral("error"));
        return;
    }

    regenTotal_ = clips.size();
    regenIndex_ = 0;
    regenDone_ = 0;
    ++regenRunId_;
    regenerating_ = true;
    setBusy(true);
    regenBtn_->setEnabled(true);
    regenBtn_->setText(QStringLiteral("停止生成"));
    updateRegenUi();
    regenStatus_->setProperty("kind", QStringLiteral("info"));
    regenStatus_->setText(
        QStringLiteral("正在通过 TTS Gateway 重新生成语音：0 / %1（英语：%2；中文：%3）")
            .arg(regenTotal_)
            .arg(regenEnVoice_, regenZhVoice_));
    regenStatus_->style()->unpolish(regenStatus_);
    regenStatus_->style()->polish(regenStatus_);
    requestNextRegenClip();
}

void SettingsDialog::requestNextRegenClip() {
    if (!regenerating_) return;
    const QVector<BundledClip> &clips = BundledAudio::instance().clips();
    if (regenIndex_ >= clips.size()) {
        regenProgress_->setValue(regenTotal_);
        finishRegeneration(true,
                           QStringLiteral("✓ 已通过 TTS Gateway 重新生成 %1 段语音。")
                               .arg(regenDone_));
        return;
    }
    const BundledClip &clip = clips.at(regenIndex_);
    const QString voice = clip.lang.compare(QStringLiteral("EN"), Qt::CaseInsensitive) == 0
                              ? regenEnVoice_
                              : regenZhVoice_;
    regenExpectedId_ =
        QStringLiteral("regen:%1:%2").arg(regenRunId_).arg(regenIndex_);
    probe_->synthesize(clip.text, voice, clip.lang, regenExpectedId_, true);
}

void SettingsDialog::finishRegeneration(bool ok, const QString &message) {
    if (!regenerating_) return;
    regenerating_ = false;
    ++regenRunId_;
    setBusy(false);
    regenBtn_->setText(QStringLiteral("重新生成全部语音"));
    if (ok) {
        gatewayRegenCheck_->setChecked(true);
        setRegenStatus(message +
                           QStringLiteral(" 已自动勾选「使用 TTS Gateway 重新生成语音」，"
                                          "点击「保存并应用」后生效。"),
                       QStringLiteral("ok"));
    } else {
        setRegenStatus(message, QStringLiteral("error"));
    }
}

void SettingsDialog::stopRegeneration() {
    if (!regenerating_) return;
    regenerating_ = false;
    ++regenRunId_;
    setBusy(false);
    regenBtn_->setText(QStringLiteral("重新生成全部语音"));
    setRegenStatus(QStringLiteral("已停止：已生成 %1 / %2 段，已生成的语音会保留在本机。")
                       .arg(regenDone_)
                       .arg(regenTotal_),
                   QStringLiteral("info"));
}

void SettingsDialog::startProbe(const QString &url) {
    if (url.trimmed().isEmpty()) {
        setStatus(QStringLiteral("网关地址留空：直接使用内置离线语音。需要更换音色时再填写网关地址。"),
                  QStringLiteral("info"));
        return;
    }
    const QString normalized = VoiceSelector::normalizeBaseUrl(url);
    if (normalized.isEmpty()) {
        setStatus(QStringLiteral("✗ 网关地址格式不正确，应类似 http://192.168.50.246:8080"),
                  QStringLiteral("error"));
        urlEdit_->setFocus();
        return;
    }
    urlEdit_->setText(normalized);
    setBusy(true);
    setStatus(QStringLiteral("正在连接 %1 …").arg(normalized), QStringLiteral("info"));
    probe_->setBaseUrl(normalized);
    probe_->fetchVoices();
}

void SettingsDialog::populateVoices(const QVector<VoiceInfo> &voices) {
    voices_ = voices;
    const QString enWanted = enCombo_->count() > 0 ? englishVoice() : initialEn_;
    const QString zhWanted = zhCombo_->count() > 0 ? chineseVoice() : initialZh_;
    enCombo_->blockSignals(true);
    zhCombo_->blockSignals(true);
    enCombo_->clear();
    zhCombo_->clear();
    for (QComboBox *combo : {enCombo_, zhCombo_}) {
        combo->addItem(VoiceSelector::autoLabel(), QStringLiteral("auto"));
    }
    QStringList added;
    for (const VoiceInfo &v : voices) {
        if (!v.enabled) continue;
        if (VoiceSelector::scoreVoice(v.id, QStringLiteral("EN")) <= -1000) continue;
        if (added.contains(v.id)) continue;
        added << v.id;
        QString label = v.id;
        if (!v.desc.isEmpty()) label += QStringLiteral("  ·  ") + v.desc;
        enCombo_->addItem(label, v.id);
        zhCombo_->addItem(label, v.id);
    }
    auto restore = [&](QComboBox *combo, const QString &wanted) {
        int idx = combo->findData(VoiceSelector::isAutoVoice(wanted) ? QStringLiteral("auto") : wanted);
        if (idx < 0) idx = 0;
        combo->setCurrentIndex(idx);
    };
    restore(enCombo_, enWanted);
    restore(zhCombo_, zhWanted);
    enCombo_->blockSignals(false);
    zhCombo_->blockSignals(false);
    updateAutoPreview();
}

void SettingsDialog::updateAutoPreview() {
    if (voices_.isEmpty()) {
        if (BundledAudio::instance().isAvailable()) {
            autoPreview_->setText(
                QStringLiteral("当前使用内置语音（英语：%1；中文：%2）。连接网关后可刷新音色列表。")
                    .arg(BundledAudio::instance().bundledVoice(QStringLiteral("EN")),
                         BundledAudio::instance().bundledVoice(QStringLiteral("ZH"))));
        } else {
            autoPreview_->setText(QStringLiteral("提示：刷新音色后，会自动挑选名字带 English / tingli 的音色。"));
        }
        return;
    }
    const QString autoEn = VoiceSelector::pickVoice(voices_, QStringLiteral("EN"));
    const QString autoZh = VoiceSelector::pickVoice(voices_, QStringLiteral("ZH"));
    autoPreview_->setText(
        QStringLiteral("自动选择结果 → 英语：%1；中文：%2").arg(autoEn, autoZh));
}

QString SettingsDialog::gatewayUrl() const {
    return VoiceSelector::normalizeBaseUrl(urlEdit_->text());
}

QString SettingsDialog::registryUrl() const {
    return VoiceSelector::normalizeRegistryUrl(registryEdit_->text());
}

QString SettingsDialog::englishVoice() const {
    return enCombo_->currentData().toString();
}

QString SettingsDialog::chineseVoice() const {
    return zhCombo_->currentData().toString();
}

void SettingsDialog::acceptFromUi() {
    const QString rawRegistry = registryEdit_->text().trimmed();
    if (!rawRegistry.isEmpty() && registryUrl().isEmpty()) {
        setStatus(QStringLiteral("✗ NAS 服务注册页地址格式不正确，应类似 http://192.168.50.60"),
                  QStringLiteral("error"));
        registryEdit_->setFocus();
        return;
    }
    if (!urlEdit_->text().trimmed().isEmpty() && gatewayUrl().isEmpty()) {
        setStatus(QStringLiteral("✗ 网关地址格式不正确；不需要连接网关时可以留空，例如 http://192.168.50.246:8080"),
                  QStringLiteral("error"));
        urlEdit_->setFocus();
        return;
    }
    if (gatewayRegenCheck_->isChecked() && gatewayUrl().isEmpty()) {
        setStatus(QStringLiteral("✗ 勾选了使用 TTS Gateway 重新生成语音，必须填写网关地址。"),
                  QStringLiteral("error"));
        urlEdit_->setFocus();
        return;
    }
    accept();
}

}  // namespace yed