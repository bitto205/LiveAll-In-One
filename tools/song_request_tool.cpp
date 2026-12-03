#include <QTextBoundaryFinder>

namespace liveaio::tools {

static const QString songRequestGiftKey = QStringLiteral("memo.song_request.gift");
static const QString songRequestLabelKey = QStringLiteral("memo.song_request.label");
static const QString songRequestFooterKey = QStringLiteral("memo.song_request.footer");
static const QString songRequestPaletteKey = QStringLiteral("memo.song_request.palette");
static const QString songRequestSkinKey = QStringLiteral("memo.song_request.skin");
static const QString songRequestRulePositionKey = QStringLiteral("memo.song_request.rule_position");
static const QString songRequestDefaultLabel = QStringLiteral("点歌");
static constexpr int kSongRequestGiftIcon = 36;
static constexpr int kSongRequestRuleFont = 23;
static constexpr int kSongRequestLabelLimit = 8;
static constexpr int kSongRequestFooterLimit = 15;
static constexpr int kSongRequestPagePadding = 16;

static QString limitSongRequestText(const QString& text, int maxChars) {
    QTextBoundaryFinder boundary(QTextBoundaryFinder::Grapheme, text);
    for (int i = 0; i < maxChars; ++i) {
        if (boundary.toNextBoundary() < 0) return text;
    }
    return text.left(boundary.position());
}

static void showSongRequestGift(QLabel* icon, const QString& gift) {
    icon->setToolTip(gift.isEmpty() ? QStringLiteral("未设置礼物") : gift.toHtmlEscaped());
    liveaio::resources::setGiftIconOnLabel(icon, g_appRoot, gift, kSongRequestGiftIcon, true);
}

struct SongRequestPalette {
    QString id;
    QString label;
    QColor panel;
    QColor accent;
    QColor text;
    QColor secondary;
    bool lace = false;
};

static const QList<SongRequestPalette>& songRequestPalettes() {
    static const QList<SongRequestPalette> palettes{
        {QStringLiteral("ocean"), QStringLiteral("深海蓝"), QColor(23, 37, 56), QColor(161, 216, 255),
         QColor(241, 248, 255), QColor(181, 197, 217)},
        {QStringLiteral("graphite"), QStringLiteral("石墨金"), QColor(41, 40, 44), QColor(255, 211, 141),
         QColor(251, 246, 234), QColor(204, 195, 183)},
        {QStringLiteral("pine"), QStringLiteral("松墨绿"), QColor(24, 45, 39), QColor(168, 235, 194),
         QColor(238, 251, 242), QColor(177, 204, 189)},
        {QStringLiteral("violet"), QStringLiteral("暮紫"), QColor(42, 34, 59), QColor(225, 193, 255),
         QColor(250, 244, 255), QColor(207, 190, 225)},
    };
    return palettes;
}

static bool songRequestUsesLace() {
    return configValue(songRequestSkinKey,
        configValue(songRequestPaletteKey).toString() == QLatin1String("blue_lace")
            ? QStringLiteral("blue_lace") : QStringLiteral("default")).toString() == QLatin1String("blue_lace");
}

static const SongRequestPalette& songRequestDefaultPalette() {
    const auto& palettes = songRequestPalettes();
    const auto saved = configValue(songRequestPaletteKey).toString();
    const auto it = std::find_if(palettes.cbegin(), palettes.cend(),
                                 [&saved](const auto& palette) { return palette.id == saved; });
    return it == palettes.cend() ? palettes.first() : *it;
}

static const SongRequestPalette& songRequestPalette() {
    static const SongRequestPalette lace{QStringLiteral("blue_lace"), QStringLiteral("蓝白蕾丝"),
        QColor(129, 155, 209), QColor(19, 42, 83), QColor(16, 32, 63), QColor(65, 83, 125), true};
    return songRequestUsesLace() ? lace : songRequestDefaultPalette();
}

static QString songRequestColorWithAlpha(const QColor& color, int alpha) {
    return QStringLiteral("rgba(%1,%2,%3,%4)")
        .arg(color.red()).arg(color.green()).arg(color.blue()).arg(alpha);
}

class SongRequestLine final : public QLabel {
public:
    SongRequestLine(const QString& text, int pixels, bool bold, QWidget* parent) : QLabel(parent), full_(text) {
        QFont face = font();
        face.setPixelSize(pixels);
        face.setBold(bold);
        setFont(face);
        setStyleSheet(QStringLiteral("font-size: %1px; font-weight: %2;").arg(pixels).arg(bold ? 700 : 400));
        setTextFormat(Qt::PlainText);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        setAccessibleName(full_);
        showText();
    }

    void setFullText(const QString& text) {
        full_ = text;
        setAccessibleName(full_);
        showText();
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QLabel::resizeEvent(event);
        showText();
    }

private:
    void showText() {
        const auto visible = fontMetrics().elidedText(full_, Qt::ElideRight, contentsRect().width());
        setText(visible);
        setToolTip(visible == full_ ? QString{} : full_.toHtmlEscaped());
    }

    QString full_;
};

class SongRequestSurface : public QFrame {
public:
    SongRequestSurface(qreal radius, QWidget* parent) : QFrame(parent), radius_(radius) {}

    void setSurfaceColors(const QColor& face, const QColor& accent, int outlineAlpha) {
        face_ = face;
        outline_ = accent;
        outline_.setAlpha(outlineAlpha);
        update();
    }

    void setLace(bool lace, const QWidget* queue = nullptr, const QWidget* footer = nullptr) {
        lace_ = lace;
        queue_ = queue;
        footer_ = footer;
        update();
    }

    void blinkCat() {
        if (!lace_ || catBlinking_) return;
        catBlinking_ = true;
        update();
        QTimer::singleShot(160, this, [this]() {
            catBlinking_ = false;
            update();
        });
    }

protected:
    void paintEvent(QPaintEvent*) override {
        if (lace_ && !laceArtwork().isNull()) {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            if (queue_ && footer_) paintLacePanel(painter);
            else paintLaceRow(painter);
            return;
        }
        const QRectF front = QRectF(rect()).adjusted(1, 1, -1, -1);
        if (front.isEmpty()) return;

        QLinearGradient fill(front.topLeft(), front.bottomLeft());
        fill.setColorAt(0, face_.lighter(142));
        fill.setColorAt(0.42, face_);
        fill.setColorAt(1, face_.darker(120));

        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(outline_, 1.2));
        painter.setBrush(fill);
        painter.drawRoundedRect(front, radius_, radius_);

        const QRectF inner = front.adjusted(2.5, 2.5, -2.5, -2.5);
        QLinearGradient bevel(inner.topLeft(), inner.bottomLeft());
        bevel.setColorAt(0, QColor(255, 255, 255, 48));
        bevel.setColorAt(0.30, QColor(255, 255, 255, 0));
        bevel.setColorAt(0.68, QColor(0, 0, 0, 0));
        bevel.setColorAt(1, QColor(0, 0, 0, 92));
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QBrush(bevel), 2.5));
        painter.drawRoundedRect(inner, radius_ - 2.5, radius_ - 2.5);
    }

private:

    void paintLaceRow(QPainter& p) const {
        const auto& art = laceArtwork();
        constexpr qreal edge = 7;
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(QRectF(0, 0, edge, height()), art, QRectF(128, 326, 23, 198));
        p.drawImage(QRectF(edge, 0, width() - 2 * edge, height()), art, QRectF(555, 326, 145, 198));
        p.drawImage(QRectF(width() - edge, 0, edge, height()), art, QRectF(1337, 326, 23, 198));
        p.setPen(QPen(QColor(57, 104, 195, 180), 0.85));
        p.drawLine(40, 10, 40, height() - 10);
    }


    struct SliceAxis {
        QList<qreal> source;
        QList<qreal> target;

        qreal map(qreal value, qsizetype slice) const {
            const qreal fraction = (value - source.at(slice)) / (source.at(slice + 1) - source.at(slice));
            return target.at(slice) + fraction * (target.at(slice + 1) - target.at(slice));
        }
    };

    static const QImage& laceArtwork() {
        static const QImage art(QDir(g_appRoot).filePath(QStringLiteral("resources/skin/song_request/blue_lace/artwork.png")));
        return art;
    }

    static void drawSlice(QPainter& p, const QImage& art, const SliceAxis& horizontal,
                          const SliceAxis& vertical, const QRectF& crop, qreal density) {
        for (qsizetype row = 0; row + 1 < vertical.source.size(); ++row) {
            for (qsizetype col = 0; col + 1 < horizontal.source.size(); ++col) {
                const QRectF cell(QPointF(horizontal.source.at(col), vertical.source.at(row)),
                                  QPointF(horizontal.source.at(col + 1), vertical.source.at(row + 1)));
                const QRectF src = cell.intersected(crop);
                if (src.isEmpty()) continue;
                const auto snap = [density](qreal value) { return qRound(value * density) / density; };
                const QRectF dest(QPointF(snap(horizontal.map(src.left(), col)), snap(vertical.map(src.top(), row))),
                                  QPointF(snap(horizontal.map(src.right(), col)), snap(vertical.map(src.bottom(), row))));
                if (!dest.isEmpty()) p.drawImage(dest, art, src);
            }
        }
    }

    static void drawHorizontalTrim(QPainter& p, const QImage& art, const SliceAxis& x, const SliceAxis& y,
                                   const QRect& crop, int pitch, qreal scale, qreal density) {
        // Keep the edge artwork at its original phase. Insert whole repeats in
        // the plain center, blending the last few source columns into the next
        // repeat so the painted stripe stays continuous across each join.
        constexpr int left = 170, right = 1040, insertion = 623;
        const qreal span = x.target.at(2) - x.target.at(1);
        const int repeats = qMax(0, qRound((span / scale - (right - left)) / pitch));
        const QRect center(left, crop.y(), right - left, crop.height());
        drawSlice(p, art, x, y, QRectF(crop.intersected(QRect(56, crop.y(), left - 56, crop.height()))), density);
        drawSlice(p, art, x, y, QRectF(crop.intersected(QRect(right, crop.y(), 1516 - right, crop.height()))), density);
        if (!repeats) {
            drawSlice(p, art, x, y, QRectF(center), density);
            return;
        }
        const int inserted = repeats * pitch;
        QImage strip(center.width() + inserted, center.height(), QImage::Format_ARGB32_Premultiplied);
        QPainter stripPainter(&strip);
        stripPainter.setCompositionMode(QPainter::CompositionMode_Source);
        stripPainter.drawImage(QPoint{}, art, QRect(left, crop.y(), insertion - left, crop.height()));
        auto motif = art.copy(insertion, crop.y(), pitch, crop.height()).convertToFormat(QImage::Format_ARGB32_Premultiplied);
        const auto join = art.copy(insertion - 8, crop.y(), 8, crop.height())
                              .convertToFormat(QImage::Format_ARGB32_Premultiplied);
        for (int row = 0; row < motif.height(); ++row) {
            auto* tail = reinterpret_cast<QRgb*>(motif.scanLine(row)) + pitch - 8;
            const auto* approach = reinterpret_cast<const QRgb*>(join.constScanLine(row));
            for (int i = 0; i < 8; ++i) {
                const auto mix = [i](int a, int b) { return (a * (7 - i) + b * i + 3) / 7; };
                tail[i] = qRgba(mix(qRed(tail[i]), qRed(approach[i])),
                               mix(qGreen(tail[i]), qGreen(approach[i])),
                               mix(qBlue(tail[i]), qBlue(approach[i])),
                               mix(qAlpha(tail[i]), qAlpha(approach[i])));
            }
        }
        for (int offset = 0; offset < inserted; offset += pitch)
            stripPainter.drawImage(QPoint(insertion - left + offset, 0), motif);
        stripPainter.drawImage(QPoint(insertion - left + inserted, 0), art,
                               QRect(insertion, crop.y(), right - insertion, crop.height()));
        stripPainter.end();

        auto rows = y;
        for (auto& value : rows.source) value -= crop.y();
        const SliceAxis columns{{0, qreal(strip.width())}, {x.target.at(1), x.target.at(2)}};
        drawSlice(p, strip, columns, rows, QRectF(strip.rect()), density);
    }

    QImage renderArtwork(qreal density) const {
        const auto& art = laceArtwork();
        const qreal queueTop = queue_->y();
        const qreal footerTop = footer_->y() - 3.0;
        const qreal scale = std::min({0.27, queueTop / 246.0, (height() - footerTop) / 158.0,
                                      (footerTop - queueTop) / 480.0, width() / 750.0});
        if (scale <= 0) return {};

        const qreal top = queueTop - 246 * scale;
        const qreal bottom = footerTop + 158 * scale;
        const SliceAxis x{{56, 170, 1040, 1516},
                          {0, 114 * scale, width() - 476 * scale, qreal(width())}};
        // The only vertical stretch on the right is the plain sugar above the wraps.
        // The bow, wrapped ribbon and cat keep identical X/Y scale.
        const SliceAxis rightY{{48, 294, 350, 374, 795, 953},
                               {top, queueTop, queueTop + 56 * scale,
                                footerTop - 421 * scale, footerTop, bottom}};
        const SliceAxis leftY{{48, 294, 795, 953}, {top, queueTop, footerTop, bottom}};

        QImage layer(QSize(qCeil(width() * density), qCeil(height() * density)), QImage::Format_ARGB32_Premultiplied);
        layer.setDevicePixelRatio(density);
        layer.fill(Qt::transparent);
        QPainter p(&layer);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.setCompositionMode(QPainter::CompositionMode_Source);

        // Match the approved artwork's paper and translucent queue field.
        // All live text and controls are regular child widgets over this layer.
        const QColor paper(253, 244, 242, 253);
        const QColor blue(110, 138, 205, 166);
        const qreal insideLeft = 32 * scale;
        const qreal insideRight = width() - 120 * scale;
        p.fillRect(QRectF(insideLeft, top + 68 * scale, insideRight - insideLeft,
                          queueTop - top - 68 * scale), paper);
        p.fillRect(QRectF(insideLeft, queueTop, insideRight - insideLeft, footerTop - queueTop), blue);
        p.fillRect(QRectF(insideLeft, footerTop, insideRight - insideLeft, bottom - footerTop - 18 * scale), paper);

        const QRectF fixedLeft[] = {{56, 128, 112, 158}, {56, 315, 51, 450},
                                   {56, 800, 143, 116}};
        for (const auto& clip : fixedLeft) drawSlice(p, art, x, leftY, clip, density);

        // Lace and straight rails stretch from one continuous source interval.
        drawHorizontalTrim(p, art, x, leftY, QRect(56, 48, 984, 80), 97, scale, density);
        drawHorizontalTrim(p, art, x, leftY, QRect(56, 286, 1311, 29), 50, scale, density);
        drawHorizontalTrim(p, art, x, leftY, QRect(56, 765, 1244, 35), 50, scale, density);
        drawHorizontalTrim(p, art, x, leftY, QRect(56, 916, 1214, 37), 95, scale, density);

        const QRectF fixedRight[] = {{1040, 48, 476, 246}, {1367, 294, 149, 56},
                                    {1367, 350, 64, 24}, {1367, 374, 149, 382},
                                    {1300, 756, 216, 44}, {1270, 800, 246, 153}};
        for (const auto& clip : fixedRight) drawSlice(p, art, x, rightY, clip, density);
        return layer;
    }

    void paintLacePanel(QPainter& p) {
        const qreal density = p.device()->devicePixelRatioF();
        const QRect geometry(queue_->y(), footer_->y(), width(), height());
        if (artworkGeometry_ != geometry || artworkDensity_ != density) {
            artworkGeometry_ = geometry;
            artworkDensity_ = density;
            artworkLayer_ = renderArtwork(density);
        }
        p.drawImage(QPointF{}, artworkLayer_);
        if (!catBlinking_) return;

        const qreal footerTop = footer_->y() - 3.0;
        const qreal scale = std::min({0.27, queue_->y() / 246.0, (height() - footerTop) / 158.0,
                                     (footerTop - queue_->y()) / 480.0, width() / 750.0});
        p.save();
        p.translate(width() - 476 * scale, footerTop);
        p.scale(scale, scale);
        p.translate(-1040, -795);
        for (const auto& eye : {QRectF(1329, 857, 26, 28), QRectF(1423, 849, 25, 31)}) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(249, 245, 241));
            p.drawEllipse(eye.adjusted(-1, -1, 1, 1));
            p.setPen(QPen(QColor(21, 37, 66), 3, Qt::SolidLine, Qt::RoundCap));
            p.drawArc(eye.adjusted(4, 9, -4, -10), 0, 180 * 16);
        }
        p.restore();
    }

    qreal radius_;
    QColor face_;
    QColor outline_;
    bool lace_ = false;
    bool catBlinking_ = false;
    QRect artworkGeometry_;
    qreal artworkDensity_ = 0;
    QImage artworkLayer_;
    const QWidget* queue_ = nullptr;
    const QWidget* footer_ = nullptr;
};

class SongRequestRow final : public SongRequestSurface {
public:
    static constexpr int kHeight = 62;
    static constexpr int kTitlePixels = 16;
    static constexpr int kUserPixels = 13;
    static constexpr int kIndexWidth = 26;
    static constexpr int kButtonWidth = 60;
    static constexpr int kSidePadding = 10;
    static constexpr int kSpacing = 10;

    SongRequestRow(const QJsonObject& item, std::function<void()> onDone, QWidget* parent)
        : SongRequestSurface(8, parent) {
        setObjectName(QStringLiteral("SongRequestRow"));
        setFixedHeight(kHeight);
        auto* row = new QHBoxLayout(this);
        row->setContentsMargins(kSidePadding, 6, kSidePadding, 6);
        row->setSpacing(kSpacing);
        index_ = new QLabel(this);
        index_->setObjectName(QStringLiteral("SongRequestIndex"));
        index_->setFixedWidth(kIndexWidth);
        index_->setAlignment(Qt::AlignCenter);
        row->addWidget(index_);
        auto* lines = new QVBoxLayout;
        lines->setSpacing(2);
        auto* title = new SongRequestLine(item.value("title").toString(), kTitlePixels, true, this);
        title->setObjectName(QStringLiteral("SongRequestTitle"));
        auto* user = new SongRequestLine(item.value("user").toString(), kUserPixels, false, this);
        user->setObjectName(QStringLiteral("SongRequestUser"));
        lines->addWidget(title);
        lines->addWidget(user);
        row->addLayout(lines, 1);
        done_ = new QPushButton(QStringLiteral("完成"), this);
        done_->setObjectName(QStringLiteral("SongRequestDone"));
        done_->setFixedSize(kButtonWidth, liveaio::util::kControlH);
        done_->setCursor(Qt::PointingHandCursor);
        liveaio::util::suppressButtonFocus(done_);
        row->addWidget(done_);
        QObject::connect(done_, &QPushButton::clicked, this, std::move(onDone));
    }

    void setIndex(int index) { index_->setText(QString::number(index)); }
    void setReady(bool ready) { done_->setEnabled(ready); }
    void applyPalette(const SongRequestPalette& palette) {
        setLace(palette.lace);
        QColor face = palette.accent;
        face.setAlpha(20);
        setSurfaceColors(face, palette.accent, 65);
    }

private:
    QLabel* index_;
    QPushButton* done_;
};

class SongRequestGiftCard final : public OverlayRuleCard {
public:
    explicit SongRequestGiftCard(QWidget* parent) : OverlayRuleCard(parent), home_(parent) {
        setObjectName(QStringLiteral("SongRequestRule"));
        setCursor(Qt::OpenHandCursor);
        const auto position = configValue(songRequestRulePositionKey).toMap();
        preferred_ = QPoint(position.value(QStringLiteral("x"), kSongRequestPagePadding).toInt(),
                            position.value(QStringLiteral("y"), kSongRequestPagePadding).toInt());

        auto* row = new QHBoxLayout(this);
        row->setContentsMargins(9, 5, 9, 5);
        row->setSpacing(8);
        icon_ = new QLabel(this);
        icon_->setObjectName(QStringLiteral("SongRequestGiftHint"));
        icon_->setFixedSize(kSongRequestGiftIcon, kSongRequestGiftIcon);
        icon_->setAlignment(Qt::AlignCenter);
        icon_->setAttribute(Qt::WA_TransparentForMouseEvents);
        row->addWidget(icon_, 0, Qt::AlignVCenter);
        label_ = new SongRequestLine({}, kSongRequestRuleFont, false, this);
        label_->setObjectName(QStringLiteral("SongRequestRuleLabel"));
        label_->setAttribute(Qt::WA_TransparentForMouseEvents);
        row->addWidget(label_, 1, Qt::AlignVCenter);
        setFixedHeight(qMax(label_->fontMetrics().height(), kSongRequestGiftIcon) + 10);
    }

    void refresh() {
        const auto gift = configValue(songRequestGiftKey).toString();
        if (icon_->toolTip().isEmpty() || gift != shownGift_) {
            shownGift_ = gift;
            showSongRequestGift(icon_, gift);
        }
        const auto text = limitSongRequestText(configValue(songRequestLabelKey, songRequestDefaultLabel).toString(),
                                               kSongRequestLabelLimit);
        label_->setFullText(text);
        const auto margins = layout()->contentsMargins();
        desiredWidth_ = qMax(80, margins.left() + margins.right() + layout()->spacing()
                                  + kSongRequestGiftIcon + label_->fontMetrics().horizontalAdvance(text) + 4);
        place();
    }

    void place() {
        if (parentWidget() != home_) {
            setFixedWidth(desiredWidth_);
            return;
        }
        const auto area = bounds();
        setFixedWidth(qMin(desiredWidth_, qMax(1, area.width())));
        move(clampPosition(preferred_));
        raise();
    }

    QPoint standalonePosition() const { return preferred_; }

    void setTextColor(const QColor& color) {
        setStyleSheet(QStringLiteral("QLabel { background: transparent; color: %1; }").arg(color.name()));
    }

    void setDragLocked(bool locked) {
        if (locked && dragging_) {
            dragging_ = false;
            setCursor(Qt::OpenHandCursor);
        }
        setAttribute(Qt::WA_TransparentForMouseEvents, locked);
    }

protected:
    void mousePressEvent(QMouseEvent* event) override {
        if (parentWidget() != home_ || event->button() != Qt::LeftButton) {
            OverlayRuleCard::mousePressEvent(event);
            return;
        }
        pressPosition_ = pos();
        dragOffset_ = event->position().toPoint();
        dragging_ = true;
        setCursor(Qt::ClosedHandCursor);
        event->accept();
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        if (parentWidget() != home_ || !dragging_ || !(event->buttons() & Qt::LeftButton)) return;
        move(clampPosition(parentWidget()->mapFromGlobal(event->globalPosition().toPoint()) - dragOffset_));
        event->accept();
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (parentWidget() != home_ || !dragging_ || event->button() != Qt::LeftButton) return;
        dragging_ = false;
        setCursor(Qt::OpenHandCursor);
        if (pos() != pressPosition_) {
            preferred_ = pos();
            writeConfigValue(songRequestRulePositionKey, QVariantMap{
                {QStringLiteral("x"), preferred_.x()}, {QStringLiteral("y"), preferred_.y()}});
        }
        event->accept();
    }

private:
    QRect bounds() const {
        constexpr int pad = kSongRequestPagePadding;
        return parentWidget()->rect().adjusted(pad, pad, -pad, -pad);
    }

    QPoint clampPosition(const QPoint& point) const {
        const auto area = bounds();
        return QPoint(qBound(area.left(), point.x(), qMax(area.left(), area.right() - width() + 1)),
                      qBound(area.top(), point.y(), qMax(area.top(), area.bottom() - height() + 1)));
    }

    QLabel* icon_;
    SongRequestLine* label_;
    QWidget* home_;
    QString shownGift_;
    QPoint preferred_;
    QPoint pressPosition_;
    QPoint dragOffset_;
    int desiredWidth_ = 80;
    bool dragging_ = false;
};

class SongRequestView final : public QWidget {
public:
    explicit SongRequestView(CoreClient* core, QWidget* parent) : QWidget(parent), core_(core) {
        setObjectName(QStringLiteral("SongRequestView"));
        auto* page = new QVBoxLayout(this);
        ruleCard_ = new SongRequestGiftCard(this);
        constexpr int pad = kSongRequestPagePadding;
        page->setContentsMargins(pad, pad + ruleCard_->height() + 10, pad, pad);

        auto* body = body_ = new SongRequestSurface(15, this);
        body->setObjectName(QStringLiteral("SongRequestBody"));
        auto* bodyLayout = bodyLayout_ = new QVBoxLayout(body);
        bodyLayout->setContentsMargins(kBodyPadding, 10, kBodyPadding, 8);
        bodyLayout->setSpacing(6);
        page->addWidget(body, 1);

        auto* format = format_ = new QLabel(QStringLiteral("点歌格式：点歌+空格+歌名"), body);
        format->setObjectName(QStringLiteral("SongRequestFormat"));
        bodyLayout->addWidget(format);

        auto* listFrame = listFrame_ = new QFrame(body);
        listFrame->setObjectName(QStringLiteral("SongRequestList"));
        auto* listOuter = new QVBoxLayout(listFrame);
        listOuter->setContentsMargins(1, 1, 1, 1);
        host_ = new QWidget(listFrame);
        list_ = new QVBoxLayout(host_);
        list_->setContentsMargins(kGap, kGap, kGap, kGap);
        list_->setSpacing(kGap);
        empty_ = new QLabel(QStringLiteral("暂无点歌"), host_);
        empty_->setObjectName(QStringLiteral("SongRequestEmpty"));
        empty_->setAlignment(Qt::AlignCenter);
        empty_->setFixedHeight(SongRequestRow::kHeight);
        list_->addWidget(empty_);
        list_->addStretch();
        auto* scroll = scrollPage(host_);
        scroll->setObjectName(QStringLiteral("SongRequestScroll"));
        scroll->setMinimumHeight(2 * SongRequestRow::kHeight + 3 * kGap);
        listOuter->addWidget(scroll);
        bodyLayout->addWidget(listFrame, 1);

        footer_ = new QLabel(body);
        footer_->setObjectName(QStringLiteral("SongRequestFooter"));
        footer_->setTextFormat(Qt::PlainText);
        footer_->setMinimumHeight(liveaio::util::kControlH);
        bodyLayout->addWidget(footer_);

        QFont titleFont = font();
        titleFont.setBold(true);
        titleFont.setPixelSize(SongRequestRow::kTitlePixels);
        const int queueWidth = QFontMetrics(titleFont).horizontalAdvance(QString(11, QChar(u'歌')))
            + SongRequestRow::kIndexWidth + SongRequestRow::kButtonWidth + 2 * SongRequestRow::kSpacing
            + 2 * SongRequestRow::kSidePadding + 2 * kGap + 2
            + scroll->verticalScrollBar()->sizeHint().width() + 2 * kBodyPadding;
        setMinimumWidth(2 * pad + queueWidth);
        refreshSettings();
        liveaio::util::onThemeChange(this, [this](const QString&) { refreshTheme(); });
        requestQueue();
    }

    void refreshSettings() {
        if (palette_ != &songRequestPalette()) refreshTheme();
        ruleCard_->refresh();
        footer_->setText(limitSongRequestText(configValue(songRequestFooterKey).toString(), kSongRequestFooterLimit));
    }

    SongRequestGiftCard* ruleCard() const { return ruleCard_; }

    void refreshTheme() {
        palette_ = &songRequestPalette();
        const auto& p = *palette_;
        ruleCard_->setTextColor(p.lace ? QColor(245, 248, 255) : p.text);
        QColor face = p.panel;
        face.setAlpha(224);
        body_->setSurfaceColors(face, p.accent, 108);
        body_->setLace(p.lace, listFrame_, footer_);
        bodyLayout_->setContentsMargins(p.lace ? 14 : kBodyPadding, p.lace ? 22 : 10,
                                       p.lace ? 37 : kBodyPadding, p.lace ? 13 : 8);
        format_->setContentsMargins(0, 0, p.lace ? 77 : 0, 0);
        footer_->setContentsMargins(0, 0, p.lace ? 49 : 0, p.lace ? 5 : 0);
        footer_->setAlignment(p.lace ? Qt::AlignCenter : Qt::AlignLeft | Qt::AlignVCenter);
        for (auto* row : std::as_const(rows_)) row->applyPalette(p);
        const auto panelStyle = p.lace
            ? QStringLiteral("QFrame#SongRequestList { background: transparent; border: none; }")
            : QStringLiteral(
            "QFrame#SongRequestList { background: %1; border: 1px solid %2;"
            " border-top-color: rgba(3,7,14,175); border-radius: 12px; }"
        ).arg(songRequestColorWithAlpha(p.panel.darker(145), 100), songRequestColorWithAlpha(p.accent, 43));
        const auto textStyle = QStringLiteral(
            "QLabel#SongRequestFormat, QLabel#SongRequestFooter { color: %1; }"
            "QLabel#SongRequestFormat { font-size: 14px; font-weight: 600; padding: 3px 7px; }"
            "QLabel#SongRequestFooter { padding: 0 7px; }"
            "QLabel#SongRequestUser, QLabel#SongRequestIndex, QLabel#SongRequestEmpty { color: %2; }"
            "QLabel#SongRequestTitle { color: %3; }"
        ).arg(p.text.name(), p.secondary.name(), p.accent.name());
        const auto buttonStyle = p.lace ? QStringLiteral(
            "QPushButton#SongRequestDone { color: #10274e; background: #c6d9fc; border: 1px solid #466bb7;"
            " border-radius: 12px; padding: 0; %1 }"
            "QPushButton#SongRequestDone:hover { background: #e3edff; }"
            "QPushButton#SongRequestDone:disabled { color: #4a6088; }"
        ).arg(liveaio::util::qssBoxHeight(liveaio::util::kControlH, 1)) : QStringLiteral(
            "QPushButton#SongRequestDone { color: %1; background: %2; border: 1px solid %3;"
            " border-radius: 7px; padding: 0; %4 }"
            "QPushButton#SongRequestDone:hover { background: %3; }"
            "QPushButton#SongRequestDone:disabled { color: %5; background: transparent; }"
        ).arg(p.text.name(), songRequestColorWithAlpha(p.accent, 20), songRequestColorWithAlpha(p.accent, 72),
              liveaio::util::qssBoxHeight(liveaio::util::kControlH, 1), songRequestColorWithAlpha(p.secondary, 152));
        setStyleSheet(liveaio::util::toolQss() + panelStyle + textStyle + buttonStyle);
    }

    void connectionChanged(bool connected) {
        if (connected) {
            requestQueue();
        } else {
            revision_ = -1;
            for (auto* row : std::as_const(rows_)) row->setReady(false);
        }
    }

    void showQueue(const QJsonObject& packet) {
        const auto revision = packet.value("revision").toInteger();
        if (revision < revision_) return;
        const bool hadSnapshot = revision_ >= 0;
        revision_ = revision;
        const auto items = packet.value("items").toArray();
        QSet<QString> ids;
        int index = 0;
        bool added = false;
        for (const auto& value : items) {
            const auto item = value.toObject();
            const auto id = item.value("id").toString();
            if (id.isEmpty() || ids.contains(id)) continue;
            ids.insert(id);
            auto* row = rows_.value(id);
            if (!row) {
                added = true;
                row = new SongRequestRow(item, [this, id]() {
                    if (!core_ || !core_->isReady()) return;
                    core_->send({{"op", "tool.song_request.complete"}, {"id", id}});
                }, host_);
                row->applyPalette(*palette_);
                rows_.insert(id, row);
                list_->insertWidget(index, row);
            } else if (list_->indexOf(row) != index) {
                list_->removeWidget(row);
                list_->insertWidget(index, row);
            }
            row->setIndex(++index);
            row->setReady(core_ && core_->isReady());
        }
        for (auto it = rows_.begin(); it != rows_.end();) {
            if (ids.contains(it.key())) {
                ++it;
                continue;
            }
            auto* row = it.value();
            list_->removeWidget(row);
            row->hide();
            row->deleteLater();
            it = rows_.erase(it);
        }
        empty_->setVisible(rows_.isEmpty());
        if (added && hadSnapshot) body_->blinkCat();
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        ruleCard_->place();
    }

private:
    static constexpr int kGap = 8;
    static constexpr int kBodyPadding = 12;

    void requestQueue() {
        if (core_) core_->send({{"op", "tool.song_request.get"}});
    }

    CoreClient* core_;
    SongRequestGiftCard* ruleCard_;
    SongRequestSurface* body_;
    QVBoxLayout* bodyLayout_;
    QLabel* format_;
    QFrame* listFrame_;
    QLabel* footer_;
    const SongRequestPalette* palette_ = nullptr;
    QWidget* host_;
    QVBoxLayout* list_;
    QLabel* empty_;
    QHash<QString, SongRequestRow*> rows_;
    qint64 revision_ = -1;
};

class SongRequestRoot final : public RippleOverlayRoot {
public:
    SongRequestRoot(QMainWindow* shell, CoreClient* core) : RippleOverlayRoot(shell) {
        clipContentToInnerFrame();
        content()->setAttribute(Qt::WA_TransparentForMouseEvents, false);
        auto* layout = new QVBoxLayout(content());
        layout->setContentsMargins(0, 0, 0, 0);
        view = new SongRequestView(core, content());
        layout->addWidget(view);
    }

    QSize componentMinimumSize() const override {
        return view->minimumSizeHint().expandedTo(view->minimumSize());
    }

    QSize minimumWindowSize() const {
        return QRect(QPoint{}, componentMinimumSize()).marginsAdded(innerFrameMargins()).size();
    }

    QList<ScreenFloatingCard> screenFloatingCards() const override {
        auto* card = view->ruleCard();
        return {{QStringLiteral("gift"), card, view, view->mapTo(this, card->standalonePosition())}};
    }

    SongRequestView* view = nullptr;

protected:
    void onChromeVisualSync(bool, bool locked, bool) override {
        if (view && !isEmbedded()) view->ruleCard()->setDragLocked(locked);
    }

    bool contentWantsMouse(const QPoint& local) const override {
        return contentControlAt(content()->pos() + local, nullptr);
    }

    bool contentControlAt(const QPoint& local, Qt::CursorShape* cursor) const override {
        const auto point = view->mapFrom(this, local);
        if (!view->rect().contains(point)) return false;
        for (auto* hit = view->childAt(point); hit && hit != view; hit = hit->parentWidget()) {
            if (hit == view->ruleCard()) {
                if (cursor) *cursor = hit->cursor().shape();
                return true;
            }
            if (qobject_cast<QAbstractButton*>(hit) || qobject_cast<QScrollBar*>(hit)) {
                if (cursor) *cursor = Qt::PointingHandCursor;
                return true;
            }
            if (qobject_cast<QScrollArea*>(hit)) {
                if (cursor) *cursor = Qt::ArrowCursor;
                return true;
            }
        }
        return false;
    }
};

class SongRequestRuntime final : public ToolRuntimeBase {
public:
    SongRequestRuntime(CoreClient* core, QObject* parent, std::function<void()> closed)
        : ToolRuntimeBase(parent), core_(core), closed_(std::move(closed)) {}

    QString toolId() const override { return QStringLiteral("song_request"); }
    bool isOverlayActive() const override {
        return OverlayHostService::instance().isToolActive(OverlayToolId::SongRequest);
    }

    void refreshSettings() {
        if (!root_) return;
        constexpr auto tool = OverlayToolId::SongRequest;
        const auto previousMinimum = root_->componentMinimumSize();
        root_->view->refreshSettings();
        if (previousMinimum == root_->componentMinimumSize()) return;
        auto& host = OverlayHostService::instance();
        if (root_->isEmbedded()) {
            host.refreshScreenComponentMinimum(tool);
        } else {
            auto* shell = host.shell(tool);
            const auto previousSize = shell->size();
            shell->setMinimumSize(root_->minimumWindowSize());
            if (shell->size() != previousSize) shell->afterShowContent();
        }
    }

    void toggleOverlay() {
        auto& host = OverlayHostService::instance();
        constexpr auto id = OverlayToolId::SongRequest;
        if (host.isToolActive(id)) {
            host.teardown(id);
            return;
        }
        root_ = new SongRequestRoot(host.shell(id), core_);
        root_->view->ensurePolished();
        const auto size = root_->minimumWindowSize();
        host.show(id, QStringLiteral("点歌备忘"), QStringLiteral("song_request_window_geometry"),
                  size.width(), size.height(), qMax(480, size.width()), size.height(), root_, [this]() {
            root_ = nullptr;
            if (closed_) closed_();
        });
    }

    void onCoreStatus(bool connected) override {
        if (root_) root_->view->connectionChanged(connected);
    }

    void onCorePacket(const QJsonObject& packet) override {
        if (root_ && packet.value("op").toString() == QStringLiteral("song_request.queue"))
            root_->view->showQueue(packet);
    }

private:
    CoreClient* core_;
    std::function<void()> closed_;
    QPointer<SongRequestRoot> root_;
};

} // namespace liveaio::tools
