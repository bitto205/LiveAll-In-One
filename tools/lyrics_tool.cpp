#include <QColorDialog>
#include <QFileDialog>
#include <QFontDatabase>
#include <QFontMetricsF>

#include "lyrics_timing.h"
#include "lyrics_sources.cpp"
#include "lyrics_media.cpp"
#include "lyrics_netease_direct.cpp"

namespace liveaio::tools::lyrics {

static constexpr int kNetEaseDirectOption = 4;

struct Appearance {
    QString font = QApplication::font().family();
    QColor fill = QColor(QStringLiteral("#FFD15C"));
    QColor text = QColor(QStringLiteral("#FFFFFF"));
    QColor translation = QColor(QStringLiteral("#E0E0E0"));
    int skin = 0;
    Player player = Player::NetEase;
    bool directNetEase = true;
    int offset = 0;
    bool showTranslation = true;
};

static Appearance loadAppearance() {
    Appearance style;
    const auto saved = configValue(QStringLiteral("lyrics_options")).toMap();
    style.font = saved.value("font", style.font).toString();
    for (auto [key, target] : {std::pair<const char*, QColor*>{"fill", &style.fill},
                               {"text", &style.text}, {"translation", &style.translation}}) {
        const QColor color(saved.value(QString::fromLatin1(key)).toString());
        if (color.isValid()) *target = color;
    }
    style.skin = qBound(0, saved.value("skin").toInt(), 1);
    bool validPlayer = false;
    const int savedPlayer = saved.value("player").toInt(&validPlayer);
    const int player = validPlayer && savedPlayer >= 0 && savedPlayer <= kNetEaseDirectOption
        ? savedPlayer : kNetEaseDirectOption;
    style.directNetEase = player == kNetEaseDirectOption;
    style.player = style.directNetEase ? Player::NetEase : static_cast<Player>(player);
    style.offset = qBound(-60000, saved.value("offset").toInt(), 60000);
    style.showTranslation = saved.value("show_translation", true).toBool();
    return style;
}

static void resolveNetEaseTrack(Track& track) {
    if (track.player != Player::NetEase || !track.neteaseId.isEmpty() || track.artist.isEmpty()) return;
    QJsonObject exact;
    QString exactId;
    for (const auto& row : readNetEaseQueue()) {
        const auto song = row.toObject().value("track").toObject();
        if (normalized(song.value("name").toString()) != normalized(track.title)
            || normalized(artistNames(song.value("artists").toArray())) != normalized(track.artist)) continue;
        const auto id = fieldId(song.value("id"));
        if (id.isEmpty()) continue;
        if (!exactId.isEmpty() && id != exactId) return;
        exact = song;
        exactId = id;
    }
    if (exactId.isEmpty()) return;
    track.neteaseId = exactId;
    if (track.duration <= 0) track.duration = exact.value("duration").toInteger();
    if (track.album.isEmpty()) track.album = exact.value("album").toObject().value("name").toString();
}

class LyricsCanvas final : public QWidget {
public:
    explicit LyricsCanvas(QWidget* parent) : QWidget(parent) {
        setObjectName(QStringLiteral("LyricsCanvas"));
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }

    Appearance appearance;
    LyricsData data;
    QString status;
    qint64 time = 0;
    bool previewFirstLine = false;

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto space = QRectF(rect()).adjusted(12, 4, -12, -4);
        if (space.isEmpty()) return;
        auto index = lineAt(data.main, time);
        if (previewFirstLine && (index < 0 || (index == 0 && data.main.at(index).text.isEmpty()))) {
            const auto first = std::find_if(data.main.cbegin(), data.main.cend(), [](const auto& line) {
                return !line.text.isEmpty();
            });
            if (first != data.main.cend()) index = first - data.main.cbegin();
        }
        if (index < 0) {
            drawLine(painter, space, status, {}, appearance.text, 0, false);
            return;
        }
        const auto& line = data.main.at(index);
        if (line.text.isEmpty()) return;
        const auto end = index + 1 < data.main.size() ? data.main.at(index + 1).start : line.start + 5000;
        QRectF mainArea = space;
        QRectF subArea = space;
        if (appearance.showTranslation && !data.translation.isEmpty()) {
            mainArea.setHeight(space.height() * 0.64);
            subArea.setTop(mainArea.bottom());
        }
        drawLine(painter, mainArea, line.text, line.words, appearance.text, qMax<qint64>(1, end - line.start), true, line.start);
        if (subArea == mainArea) return;
        // Separate timestamp tracks can differ slightly around a line boundary.
        const auto translated = lineAt(data.translation, line.start + 600);
        if (translated >= 0 && qAbs(data.translation.at(translated).start - line.start) <= 1500) {
            drawLine(painter, subArea, data.translation.at(translated).text, {}, appearance.translation, 0, false);
        }
    }

private:
    void drawLine(QPainter& painter, const QRectF& area, const QString& text,
                  const QVector<LyricWord>& words, const QColor& color, qint64 span, bool filled, qint64 start = 0) const {
        if (text.isEmpty() || area.height() < 8 || area.width() < 8) return;
        QFont font(appearance.font);
        font.setWeight(filled ? QFont::Bold : QFont::Medium);
        font.setPixelSize(qBound(8, qRound(area.height() * 0.73), filled ? 180 : 88));
        auto metrics = QFontMetricsF(font);
        const auto available = area.width() - 8;
        const auto advance = metrics.horizontalAdvance(text);
        if (advance > available) {
            font.setPixelSize(qMax(8, int(font.pixelSize() * available / advance)));
            metrics = QFontMetricsF(font);
        }
        const qreal width = metrics.horizontalAdvance(text);
        const qreal x = area.center().x() - width / 2;
        const qreal y = area.center().y() + (metrics.ascent() - metrics.descent()) / 2;
        QPainterPath shape;
        shape.addText(QPointF(x, y), font, text);

        painter.save();
        painter.setClipRect(area);
        if (appearance.skin == 1) {
            painter.strokePath(shape, QPen(QColor(20, 20, 24, 230), qMax(2.0, font.pixelSize() * 0.12),
                                           Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        } else {
            painter.fillPath(shape.translated(1.0, 2.0), QColor(0, 0, 0, 190));
        }
        painter.fillPath(shape, color);
        if (filled) {
            qreal reveal = 0.0;
            if (words.isEmpty()) {
                const auto elapsed = time - start;
                reveal = width * qBound<qreal>(0, qreal(elapsed) / span, 1);
            } else {
                qsizetype prior = 0;
                for (const auto& word : words) {
                    if (time < word.start) break;
                    const auto before = metrics.horizontalAdvance(text.left(prior));
                    const auto after = metrics.horizontalAdvance(text.left(word.textEnd));
                    const auto progress = qBound<qreal>(0, qreal(time - word.start) / qMax<qint64>(1, word.end - word.start), 1);
                    reveal = before + (after - before) * progress;
                    prior = word.textEnd;
                    if (time < word.end) break;
                }
            }
            painter.setClipRect(QRectF(area.left(), area.top(), qMax<qreal>(0, x + reveal - area.left()), area.height()), Qt::IntersectClip);
            painter.fillPath(shape, appearance.fill);
        }
        painter.restore();
    }
};

class LyricsRoot final : public RippleOverlayRoot {
public:
    explicit LyricsRoot(QMainWindow* host) : RippleOverlayRoot(host) {
        clipContentToInnerFrame();
        canvas = new LyricsCanvas(content());
        canvas->show();
    }

    qreal componentAspect() const override { return 4.0; }
    LyricsCanvas* canvas = nullptr;

protected:
    void onContentGeometryChanged() override {
        if (canvas) canvas->setGeometry(content()->rect());
    }
};

class LyricsRuntime final : public ToolRuntimeBase {
public:
    LyricsRuntime(QObject* parent, std::function<void()> closed)
        : ToolRuntimeBase(parent), closed_(std::move(closed)), media_(this), direct_(this), lookup_(this), appearance_(loadAppearance()) {
        media_.onFrame = [this](const auto& frame) { receive(frame); };
        direct_.onFrame = [this](const auto& frame) { receive(frame); };
        media_.onFailure = [this]() { setStatus(QStringLiteral("无法读取 Windows 媒体会话")); };
        timer_.setInterval(33);
        QObject::connect(&timer_, &QTimer::timeout, this, [this]() {
            if (playing_ && root_ && root_->isVisible() && !root_->canvas->data.main.isEmpty()) repaintLyrics();
        });
    }

    QString toolId() const override { return QStringLiteral("lyrics"); }
    bool isOverlayActive() const override { return OverlayHostService::instance().isToolActive(OverlayToolId::Lyrics); }
    const Appearance& appearance() const { return appearance_; }
    QString status() const { return status_; }
    bool canAlignManually() const { return !appearance_.directNetEase && !trackKey_.isEmpty() && !timeline_; }

    void applyAppearance(const Appearance& value) {
        const bool playerChanged = appearance_.player != value.player || appearance_.directNetEase != value.directNetEase;
        appearance_ = value;
        writeConfigValue(QStringLiteral("lyrics_options"), QVariantMap{
            {"font", value.font}, {"fill", value.fill.name()}, {"text", value.text.name()},
            {"translation", value.translation.name()}, {"skin", value.skin}, {"player", value.directNetEase ? kNetEaseDirectOption : int(value.player)},
            {"offset", value.offset}, {"show_translation", value.showTranslation}});
        if (!root_) return;
        root_->canvas->appearance = value;
        if (playerChanged) {
            resetTrack();
            startPlaybackSource();
        }
        repaintLyrics();
    }

    void toggleOverlay() {
        auto& host = OverlayHostService::instance();
        if (isOverlayActive()) { host.teardown(OverlayToolId::Lyrics); return; }
        root_ = new LyricsRoot(host.shell(OverlayToolId::Lyrics));
        root_->canvas->appearance = appearance_;
        resetTrack();
        host.show(OverlayToolId::Lyrics, QStringLiteral("歌词"), QStringLiteral("lyrics_window_geometry"),
                  256, 92, 656, 200, root_, [this]() {
            root_ = nullptr;
            timer_.stop();
            lookup_.cancel();
            media_.stop();
            direct_.stop();
            setStatus(QStringLiteral("悬浮窗已关闭"));
            if (closed_) closed_();
        });
        timer_.start();
        startPlaybackSource();
    }

    bool importLrc(const QString& path, bool translation) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024) return false;
        auto lines = parseLrc(QString::fromUtf8(file.readAll()));
        if (lines.isEmpty()) return false;
        if (translation) local_.translation = std::move(lines);
        else local_.main = std::move(lines);
        local_.source = QStringLiteral("本地 LRC");
        if (root_) {
            if (!local_.main.isEmpty()) lookup_.cancel();
            repaintData();
        }
        return true;
    }

    void clearLocal() {
        local_ = {};
        if (root_) findLyrics();
    }

    void alignFromHere() {
        if (!canAlignManually()) return;
        anchor_ = 0;
        clock_.start();
        repaintLyrics();
    }

private:
    void startPlaybackSource() {
        if (appearance_.directNetEase) {
            media_.stop();
            direct_.start();
        } else {
            direct_.stop();
            media_.start(appearance_.player);
        }
    }

    void resetTrack() {
        lookup_.cancel();
        track_ = {};
        trackKey_.clear();
        playing_ = false;
        searching_ = false;
        lastPosition_ = -1;
        lastSampleStamp_ = 0;
        timeline_ = false;
        anchor_ = 0;
        clock_.start();
        remote_ = {};
        setStatus(!local_.main.isEmpty() ? QStringLiteral("本地 LRC · 等待音乐播放器")
            : appearance_.directNetEase ? QStringLiteral("等待网易云音乐")
            : appearance_.player == Player::NetEase ? QStringLiteral("等待网易云音乐 · 请在播放器设置中开启 SMTC")
            : appearance_.player == Player::Auto ? QStringLiteral("等待音乐播放器")
            : QStringLiteral("等待%1 · 请在播放器设置中开启 SMTC").arg(playerName(appearance_.player)));
        repaintData();
    }

    qint64 position() const { return anchor_ + (playing_ && clock_.isValid() ? clock_.elapsed() : 0); }

    void receive(const QJsonObject& frame) {
        if (!root_) return;
        const auto title = frame.value("title").toString().trimmed();
        if (title.isEmpty()) {
            if (!trackKey_.isEmpty()) resetTrack();
            if (appearance_.directNetEase) {
                const auto status = frame.value("status").toString();
                setStatus(status.isEmpty() ? QStringLiteral("等待网易云音乐") : status);
            }
            return;
        }
        Track next{title, frame.value("artist").toString(), frame.value("album").toString(),
                   frame.value("song").toString(), frame.value("duration").toInteger(),
                   static_cast<Player>(qBound(0, frame.value("player").toInt(), 3))};
        const auto key = QStringList{frame.value("id").toString(), next.title, next.artist, next.album, next.neteaseId}.join(QChar(0x1f));
        const bool changed = trackKey_ != key;
        const auto reported = frame.value("position").toInteger(-1);
        const auto stamp = frame.value("stamp").toInteger();
        const bool directSample = frame.value("direct").toBool();
        const bool timeline = stamp > 0 && reported >= 0 && (directSample || next.duration > 0 || reported > 0);
        const bool playing = frame.value("playing").toBool() && (!directSample || timeline);
        if (changed || playing != playing_ || (timeline && (!timeline_ || reported != lastPosition_
            || (directSample && stamp != lastSampleStamp_)))) {
            const auto age = playing ? std::clamp<qint64>(QDateTime::currentMSecsSinceEpoch() - stamp, 0, 5000) : 0;
            anchor_ = timeline ? qMax<qint64>(0, reported) + age : (changed ? 0 : position());
            clock_.start();
        }
        playing_ = playing;
        timeline_ = timeline;
        lastPosition_ = reported;
        lastSampleStamp_ = stamp;
        if (changed) {
            resolveNetEaseTrack(next);
            track_ = std::move(next);
            trackKey_ = key;
            findLyrics();
        } else if (next.duration > 0) {
            track_.duration = next.duration;
        }
        updateStatus();
        repaintLyrics();
    }

    void findLyrics() {
        lookup_.cancel();
        remote_ = {};
        searching_ = !trackKey_.isEmpty() && local_.main.isEmpty();
        if (searching_) {
            lookup_.search(track_, [this](LyricsData result) {
                remote_ = std::move(result);
                searching_ = false;
                repaintData();
                updateStatus();
            });
        }
        repaintData();
        updateStatus();
    }

    void updateStatus() {
        if (trackKey_.isEmpty()) return;
        const auto source = local_.main.isEmpty() ? remote_.source : local_.source;
        setStatus(QStringLiteral("%1 · %2%3").arg(track_.title,
            searching_ ? QStringLiteral("正在匹配歌词") : (source.isEmpty() ? QStringLiteral("未找到同步歌词") : source),
            appearance_.directNetEase ? (timeline_ ? QStringLiteral(" · 直连进度") : QStringLiteral(" · 等待播放进度"))
                : (timeline_ ? QString() : QStringLiteral(" · 无进度，使用估算同步"))));
    }

    void setStatus(const QString& text) {
        status_ = text;
        if (root_ && root_->canvas->status != text) {
            root_->canvas->status = text;
            root_->canvas->update();
        }
    }

    void repaintData() {
        if (!root_) return;
        auto data = local_.main.isEmpty() ? remote_ : local_;
        if (!local_.translation.isEmpty()) data.translation = local_.translation;
        root_->canvas->data = std::move(data);
        repaintLyrics();
    }

    void repaintLyrics() {
        if (!root_) return;
        root_->canvas->time = position() + appearance_.offset;
        root_->canvas->previewFirstLine = !timeline_;
        root_->canvas->update();
    }

    std::function<void()> closed_;
    MediaSessionReader media_;
    NetEaseDirectReader direct_;
    LyricsLookup lookup_;
    Appearance appearance_;
    LyricsRoot* root_ = nullptr;
    QTimer timer_;
    QElapsedTimer clock_;
    Track track_;
    QString trackKey_;
    QString status_ = QStringLiteral("悬浮窗已关闭");
    LyricsData local_;
    LyricsData remote_;
    qint64 anchor_ = 0;
    qint64 lastPosition_ = -1;
    qint64 lastSampleStamp_ = 0;
    bool playing_ = false;
    bool timeline_ = false;
    bool searching_ = false;
};

class LyricsPanel final : public TabbedToolWindow {
public:
    LyricsPanel(CoreClient* core, LyricsRuntime* runtime)
        : TabbedToolWindow(core, {QStringLiteral("悬浮窗"), QStringLiteral("外观")}),
          runtime_(runtime), style_(runtime->appearance()) {
        setWindowTitle(QStringLiteral("歌词设置"));
        resize(560, 470);
        auto* playback = new QWidget;
        auto* look = new QWidget;
        addTabPage(scrollPage(playback));
        addTabPage(scrollPage(look));
        auto* layout = pageLayout(playback);
        auto* lookLayout = pageLayout(look);
        auto* open = makeButton(QStringLiteral("打开悬浮窗"));
        auto* status = new QLabel(playback);
        status->setObjectName(QStringLiteral("ToolTip"));
        status->setWordWrap(true);
        auto* windowCard = sectionCard(QStringLiteral("悬浮歌词"), {{QStringLiteral("悬浮窗"), open}}, playback);
        windowCard->layout()->addWidget(status);
        layout->addWidget(windowCard);

        auto* font = new liveaio::util::ThemedComboBox(look);
        font->setObjectName(QStringLiteral("LyricsFontPicker"));
        auto families = QFontDatabase::families();
        if (!families.contains(style_.font)) families.prepend(style_.font);
        font->addItems(families);
        font->setCurrentText(style_.font);
        const QStringList skins{QStringLiteral("填充"), QStringLiteral("描边填充")};
        auto* skin = new liveaio::util::ThemedComboBox(look);
        skin->addItems(skins);
        skin->setCurrentText(skins.at(style_.skin));
        const QStringList players{playerName(Player::Auto), playerName(Player::QQ), playerName(Player::NetEase),
                                  playerName(Player::Kugou), QStringLiteral("网易云直连")};
        auto* player = new liveaio::util::ThemedComboBox(playback);
        player->addItems(players);
        player->setCurrentText(style_.directNetEase ? players.last() : playerName(style_.player));
        for (auto* combo : {font, skin, player}) combo->setMinimumWidth(210);
        auto* offset = new liveaio::util::ThemedSpinBox(playback);
        offset->setRange(-60000, 60000);
        offset->setSingleStep(100);
        offset->setSuffix(QStringLiteral(" ms"));
        offset->setValue(style_.offset);
        auto* translation = makeButton(style_.showTranslation ? QStringLiteral("已显示") : QStringLiteral("已隐藏"));
        translation->setCheckable(true);
        translation->setChecked(style_.showTranslation);
        auto* playbackCard = sectionCard(QStringLiteral("播放与同步"), {
            {QStringLiteral("播放器"), player}, {QStringLiteral("歌词偏移"), offset}}, playback);
        auto* smtcHint = new QLabel(QStringLiteral("使用 QQ 音乐或酷狗音乐时，请先在播放器设置中开启系统媒体传输控件（SMTC）。"), playbackCard);
        smtcHint->setObjectName(QStringLiteral("ToolTip"));
        smtcHint->setWordWrap(true);
        smtcHint->setVisible(!style_.directNetEase);
        playbackCard->layout()->addWidget(smtcHint);
        layout->addWidget(playbackCard);
        lookLayout->addWidget(sectionCard(QStringLiteral("皮肤和字体"), {
            {QStringLiteral("皮肤"), skin}, {QStringLiteral("本机字体"), font}}, look));
        lookLayout->addWidget(sectionCard(QStringLiteral("着色和翻译"), {
            {QStringLiteral("主歌词颜色"), colorButton(&Appearance::text)},
            {QStringLiteral("进度填色"), colorButton(&Appearance::fill)},
            {QStringLiteral("译文颜色"), colorButton(&Appearance::translation)},
            {QStringLiteral("显示独立译文"), translation}}, look));

        auto* importMain = makeButton(QStringLiteral("导入歌词"));
        auto* importTranslation = makeButton(QStringLiteral("导入翻译"));
        auto* clear = makeButton(QStringLiteral("恢复在线匹配"));
        auto* align = makeButton(QStringLiteral("从头对齐"));
        layout->addWidget(sectionCard(QStringLiteral("歌词来源"), {
            {QStringLiteral("本地原文"), importMain}, {QStringLiteral("本地译文"), importTranslation},
            {QStringLiteral("在线歌词"), clear}, {QStringLiteral("估算同步"), align}}, playback));
        layout->addStretch();
        lookLayout->addStretch();
        switchTab(0);

        QObject::connect(open, &QPushButton::clicked, this, [this]() { runtime_->toggleOverlay(); });
        font->setOnChange([this](const QString& value) { style_.font = value; apply(); });
        skin->setOnChange([this, skins](const QString& value) { style_.skin = int(skins.indexOf(value)); apply(); });
        player->setOnChange([this, players, smtcHint](const QString& value) {
            const auto index = players.indexOf(value);
            style_.directNetEase = index == kNetEaseDirectOption;
            style_.player = style_.directNetEase ? Player::NetEase : static_cast<Player>(index);
            smtcHint->setVisible(!style_.directNetEase);
            apply();
        });
        QObject::connect(offset, &QSpinBox::valueChanged, this, [this](int value) { style_.offset = value; apply(); });
        QObject::connect(translation, &QPushButton::toggled, this, [this, translation](bool on) {
            translation->setText(on ? QStringLiteral("已显示") : QStringLiteral("已隐藏"));
            style_.showTranslation = on;
            apply();
        });
        QObject::connect(importMain, &QPushButton::clicked, this, [this]() { importFile(false); });
        QObject::connect(importTranslation, &QPushButton::clicked, this, [this]() { importFile(true); });
        QObject::connect(clear, &QPushButton::clicked, this, [this]() { info_.clear(); runtime_->clearLocal(); });
        QObject::connect(align, &QPushButton::clicked, this, [this]() { info_.clear(); runtime_->alignFromHere(); });
        const auto refresh = [this, open, status, align]() {
            const auto owner = OverlayHostService::instance().screenOwner(OverlayToolId::Lyrics);
            open->setEnabled(owner.isEmpty());
            open->setText(!owner.isEmpty() ? QStringLiteral("大屏中") : runtime_->isOverlayActive()
                          ? QStringLiteral("关闭悬浮窗") : QStringLiteral("打开悬浮窗"));
            status->setText(info_.isEmpty() ? runtime_->status() : info_);
            align->setEnabled(runtime_->canAlignManually());
        };
        auto* poll = new QTimer(this);
        QObject::connect(poll, &QTimer::timeout, this, refresh);
        poll->start(250);
        refresh();
    }

    QString toolId() const override { return QStringLiteral("lyrics"); }
    void onCorePacket(const QJsonObject&) override {}

private:
    static QVBoxLayout* pageLayout(QWidget* page) {
        auto* layout = new QVBoxLayout(page);
        layout->setContentsMargins(24, 20, 24, 20);
        layout->setSpacing(16);
        return layout;
    }

    liveaio::util::ChromeButton* makeButton(const QString& text) {
        return new liveaio::util::ChromeButton(text, centralWidget(), liveaio::util::kControlH,
                                               liveaio::util::ControlVariant::Outlined);
    }

    QWidget* colorButton(QColor Appearance::* member) {
        auto* button = makeButton((style_.*member).name(QColor::HexRgb).toUpper());
        QObject::connect(button, &QPushButton::clicked, this, [this, button, member]() {
            QColorDialog dialog(style_.*member, this);
            dialog.setWindowTitle(QStringLiteral("选择颜色"));
            dialog.setOption(QColorDialog::DontUseNativeDialog);
            applyDialogTheme(dialog);
            if (dialog.exec() != QDialog::Accepted) return;
            const auto picked = dialog.selectedColor();
            style_.*member = picked;
            button->setText(picked.name().toUpper());
            apply();
        });
        return button;
    }

    void apply() { info_.clear(); runtime_->applyAppearance(style_); }

    static void applyDialogTheme(QDialog& dialog) {
        const auto& colors = theme();
        auto palette = dialog.palette();
        palette.setColor(QPalette::Window, QColor(colors.bg));
        palette.setColor(QPalette::Base, QColor(colors.card));
        palette.setColor(QPalette::Button, QColor(colors.card));
        palette.setColor(QPalette::Text, QColor(colors.text));
        palette.setColor(QPalette::WindowText, QColor(colors.text));
        palette.setColor(QPalette::ButtonText, QColor(colors.text));
        palette.setColor(QPalette::Highlight, QColor(colors.hover));
        palette.setColor(QPalette::HighlightedText, QColor(colors.text));
        dialog.setPalette(palette);
        dialog.setStyleSheet(liveaio::util::toolQss() + QStringLiteral(
            "QDialog { background: %1; } QAbstractItemView { background: %2; }"
            "QAbstractItemView::item:selected { background: %3; color: %4; }")
            .arg(colors.bg, colors.card, colors.hover, colors.text));
    }

    void importFile(bool translation) {
        QFileDialog dialog(this, translation ? QStringLiteral("导入翻译") : QStringLiteral("导入歌词"),
                           QString(), QStringLiteral("LRC (*.lrc)"));
        dialog.setOption(QFileDialog::DontUseNativeDialog);
        dialog.setFileMode(QFileDialog::ExistingFile);
        applyDialogTheme(dialog);
        if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty()) return;
        const auto path = dialog.selectedFiles().first();
        info_ = runtime_->importLrc(path, translation) ? QStringLiteral("已导入本地 LRC") : QStringLiteral("LRC 中没有可用的时间戳");
    }

    LyricsRuntime* runtime_;
    Appearance style_;
    QString info_;
};

} // namespace liveaio::tools::lyrics
