namespace liveaio::tools {

class OverlayDemoGuide final : public QWidget {
public:
    OverlayDemoGuide(RippleOverlayRoot* strip, QWidget* parent)
        : QWidget(parent), controls_(strip->demoControls()) {
        setObjectName(QStringLiteral("OverlayDemoGuide"));
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(RippleOverlayRoot::kShadowW + 4 * RippleOverlayRoot::kBtnW + 14,
                                   4, 6, 0);
        layout->setSpacing(6);
        const QStringList captions{
            QStringLiteral("合并大屏 · 选中此窗口"),
            QStringLiteral("置顶 · 保持在其他窗口上方"),
            QStringLiteral("锁定 · 防止误拖和缩放"),
            QStringLiteral("边框 · 显示或隐藏窗口边框"),
        };
        for (qsizetype row = 0; row < captions.size(); ++row) {
            auto* label = new QLabel(captions.at(row), this);
            label->setWordWrap(true);
            labels_.append(label);
            layout->addWidget(label);
            auto* control = controls_.at(controls_.size() - row - 1);
            control->setToolTip(captions.at(row));
            connect(control, &QPushButton::clicked, this, [this, row]() {
                activeRow_ = row;
                refreshColors();
            });
        }
        liveaio::util::onThemeChange(this, [this](const QString&) { refreshColors(); });
        refreshColors();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        for (qsizetype row = 0; row < labels_.size(); ++row) {
            const auto* control = controls_.at(controls_.size() - row - 1);
            const qreal x = mapFromGlobal(control->mapToGlobal(control->rect().center())).x();
            const qreal y = labels_.at(row)->geometry().center().y();
            const qreal end = labels_.at(row)->x() - 6;
            QColor color(row == activeRow_ ? theme().text : theme().textMuted);
            color.setAlpha(row == activeRow_ ? 240 : 165);
            painter.setPen(QPen(color, row == activeRow_ ? 1.6 : 1.1, Qt::SolidLine,
                                Qt::RoundCap, Qt::RoundJoin));
            QPainterPath connector(QPointF(x, 1));
            connector.lineTo(x, y - 4);
            connector.quadTo(x, y, x + 4, y);
            connector.lineTo(end, y);
            painter.drawPath(connector);
            painter.drawPolyline(QPolygonF{QPointF(x - 3, 5), QPointF(x, 1), QPointF(x + 3, 5)});
        }
    }

private:
    void refreshColors() {
        for (qsizetype row = 0; row < labels_.size(); ++row) {
            labels_.at(row)->setStyleSheet(QStringLiteral("background: transparent; color: %1;")
                .arg(row == activeRow_ ? theme().text : theme().textMuted));
        }
        update();
    }

    QList<QPushButton*> controls_;
    QList<QLabel*> labels_;
    qsizetype activeRow_ = -1;
};

static QWidget* createOverlayDemo(QWidget* parent) {
    auto* demo = new QWidget(parent);
    auto* layout = new QVBoxLayout(demo);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto* host = new SharedOverlayShell({}, demo);
    auto* strip = new RippleOverlayRoot(host);
    strip->setDemoStrip();
    host->mountNewRoot(strip);
    host->setFixedHeight(RippleOverlayRoot::kTopbarH);
    host->setMinimumWidth(180);
    strip->setOnMergeClicked([strip, selected = false]() mutable {
        selected = !selected;
        strip->setMergeSelected(selected);
    });
    layout->addWidget(host);
    layout->addWidget(new OverlayDemoGuide(strip, demo));
    return demo;
}

class ScreenSelectionFrame final : public QWidget {
public:
    explicit ScreenSelectionFrame(QWidget* parent) : QWidget(parent) {
        setObjectName(QStringLiteral("BigScreenSelectionFrame"));
        setMouseTracking(true);
        setAttribute(Qt::WA_NoMousePropagation);
        hide();
    }

    std::function<void(const QRect&)> onGeometryChanged;
    std::function<void()> onEditFinished;
    QSize componentMinimum;
    qreal componentAspect = 0.0;

    bool controlAt(const QPoint& pos, Qt::CursorShape* cursor) const {
        const auto edges = start_.isValid() ? edges_ : edgesAt(pos);
        if (!start_.isValid() && !moveHandle().contains(pos) && !edges) return false;
        if (!cursor) return true;
        const bool horizontal = edges.testAnyFlags(Qt::LeftEdge | Qt::RightEdge);
        const bool vertical = edges.testAnyFlags(Qt::TopEdge | Qt::BottomEdge);
        if (horizontal && vertical) {
            *cursor = (edges.testFlag(Qt::LeftEdge) == edges.testFlag(Qt::TopEdge))
                ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor;
        } else if (horizontal) {
            *cursor = Qt::SizeHorCursor;
        } else {
            *cursor = vertical ? Qt::SizeVerCursor : Qt::SizeAllCursor;
        }
        return true;
    }

protected:
    void resizeEvent(QResizeEvent*) override {
        hitRegion_ = QRegion(rect()).subtracted(QRegion(rect().adjusted(kGrip, kGrip, -kGrip, -kGrip)))
            .united(QRegion(moveHandle()));
        setMask(hitRegion_);
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        auto outline = RippleOverlayRoot::overlayEditOutline();
        const QColor gold(176, 139, 49);
        // Give the transparent gaps a hit surface on Windows layered windows.
        p.setClipRegion(hitRegion_);
        p.fillRect(rect(), QColor(0, 0, 0, 8));
        outline.setColor(gold);
        p.setPen(outline);
        p.drawRect(rect().adjusted(2, 2, -3, -3));
        p.setPen(Qt::NoPen);
        for (const QPoint corner : {QPoint(4, 4), QPoint(width() - 5, 4),
                                    QPoint(4, height() - 5), QPoint(width() - 5, height() - 5)}) {
            p.fillRect(QRect(corner - QPoint(2, 2), QSize(5, 5)), gold);
        }
        const auto center = QRectF(moveHandle()).center();
        p.translate(center);
        p.setPen(QPen(gold, 1.2));
        p.setBrush(QColor(28, 25, 19, 224));
        p.drawRoundedRect(QRectF(-11, -11, 22, 22), 4, 4);
        p.setPen(QPen(gold, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        for (int i = 0; i < 4; ++i) {
            p.drawLine(QPointF(0, 0), QPointF(0, -7));
            p.drawPolyline(QPolygonF{QPointF(-2.5, -4.5), QPointF(0, -7), QPointF(2.5, -4.5)});
            p.rotate(90);
        }
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) return;
        const auto pos = event->position().toPoint();
        if (!controlAt(pos, nullptr)) return;
        edges_ = moveHandle().contains(pos) ? Qt::Edges{} : edgesAt(pos);
        start_ = geometry();
        anchor_ = event->globalPosition().toPoint();
        event->accept();
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        const auto pos = event->position().toPoint();
        if (!(event->buttons() & Qt::LeftButton)) {
            Qt::CursorShape cursor;
            if (controlAt(pos, &cursor)) setCursor(cursor);
            return;
        }
        if (!start_.isValid() || !parentWidget() || !onGeometryChanged) return;
        const auto delta = event->globalPosition().toPoint() - anchor_;
        const auto area = parentWidget()->size();
        QRect next = start_;
        if (edges_) {
            next = resizedGeometry(delta, area);
        } else {
            next.moveTo(qBound(0, start_.x() + delta.x(), qMax(0, area.width() - start_.width())),
                        qBound(0, start_.y() + delta.y(), qMax(0, area.height() - start_.height())));
        }
        if (next != geometry()) onGeometryChanged(next);
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) return;
        finishDrag();
    }

    void hideEvent(QHideEvent* event) override {
        finishDrag();
        QWidget::hideEvent(event);
    }

private:
    static constexpr int kGrip = 9;
    void finishDrag() {
        const auto start = std::exchange(start_, QRect{});
        if (start.isValid() && start != geometry() && onEditFinished) onEditFinished();
    }

    QRect moveHandle() const {
        constexpr int size = 26;
        return QRect((width() - size) / 2, (height() - size) / 2, size, size);
    }

    Qt::Edges edgesAt(const QPoint& pos) const {
        Qt::Edges edges;
        if (!rect().contains(pos)) return edges;
        if (pos.x() < kGrip) edges |= Qt::LeftEdge;
        else if (pos.x() >= width() - kGrip) edges |= Qt::RightEdge;
        if (pos.y() < kGrip) edges |= Qt::TopEdge;
        else if (pos.y() >= height() - kGrip) edges |= Qt::BottomEdge;
        return edges;
    }

    QRect resizedGeometry(const QPoint& delta, const QSize& area) const {
        const bool left = edges_.testFlag(Qt::LeftEdge);
        const bool top = edges_.testFlag(Qt::TopEdge);
        const bool horizontal = left || edges_.testFlag(Qt::RightEdge);
        const bool vertical = top || edges_.testFlag(Qt::BottomEdge);
        const int right = start_.x() + start_.width();
        const int bottom = start_.y() + start_.height();
        const int maxW = left ? right : area.width() - start_.x();
        const int maxH = top ? bottom : area.height() - start_.y();
        const int dx = horizontal ? (left ? -delta.x() : delta.x()) : 0;
        const int dy = vertical ? (top ? -delta.y() : delta.y()) : 0;
        int width = start_.width() + dx;
        int height = start_.height() + dy;
        if (componentAspect > 0.0) {
            if (!horizontal || (vertical && qAbs(dy) * componentAspect > qAbs(dx))) {
                width = qRound(height * componentAspect);
            }
            const int minWidth = qMax(componentMinimum.width(), qCeil(componentMinimum.height() * componentAspect));
            const int maxWidth = qMin(maxW, qCeil((maxH + 0.5) * componentAspect) - 1);
            if (maxWidth < minWidth) return start_;
            width = qBound(minWidth, width, maxWidth);
            height = qRound(width / componentAspect);
        } else {
            width = qBound(qMin(componentMinimum.width(), maxW), width, maxW);
            height = qBound(qMin(componentMinimum.height(), maxH), height, maxH);
        }
        return QRect(left ? right - width : start_.x(), top ? bottom - height : start_.y(), width, height);
    }

    QRegion hitRegion_;
    Qt::Edges edges_;
    QRect start_;
    QPoint anchor_;
};

class BigScreenRoot final : public RippleOverlayRoot {
public:
    explicit BigScreenRoot(QMainWindow* window) : RippleOverlayRoot(window) {
        setObjectName(QStringLiteral("BigScreenCanvas"));
        content()->setAttribute(Qt::WA_TransparentForMouseEvents, false);
        clipContentToInnerFrame();
        frame_ = new ScreenSelectionFrame(content());
        frame_->onGeometryChanged = [this](const QRect& geometry) {
            if (!selected_) return;
            selected_->setGeometry(geometry);
            frame_->setGeometry(geometry);
        };
        frame_->onEditFinished = [this]() {
            if (onLayoutChanged) onLayoutChanged();
        };
        saveGeometry_ = new QTimer(this);
        saveGeometry_->setSingleShot(true);
        saveGeometry_->setInterval(150);
        QObject::connect(saveGeometry_, &QTimer::timeout, this, [this]() {
            if (onLayoutChanged) onLayoutChanged();
        });
#ifdef Q_OS_WIN
        outsidePress_ = new QTimer(this);
        outsidePress_->setInterval(30);
        QObject::connect(outsidePress_, &QTimer::timeout, this, [this]() {
            const bool down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0
                || (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
            if (down && !pointerDown_) {
                POINT point{};
                if (GetCursorPos(&point)) {
                    const HWND hit = WindowFromPoint(point);
                    const HWND host = reinterpret_cast<HWND>(hostWindow()->winId());
                    if (GetAncestor(hit, GA_ROOT) != host) selectComponent(nullptr);
                }
            }
            pointerDown_ = down;
        });
#endif
        qApp->installEventFilter(this);
    }

    std::function<void()> onLayoutChanged;
    void addComponent(const QString& tool, RippleOverlayRoot* component, const QRect& geometry,
                      const QMap<QString, QPoint>& cardPositions = {}) {
        component->setProperty("bigScreenComponent", tool);
        components_.insert(tool, component);
        // Saved rectangles are relative to the window, including its shadow.
        // Widget coordinates start at the inner edge of the frame.
        const auto pos = geometry.topLeft() - content()->pos();
        component->setGeometry(QRect(QPoint(qMax(0, pos.x()), qMax(0, pos.y())),
                                     fitComponentSize(component, geometry.size())));
        if (component->componentChromeWidth() > 0) {
            chromeComponent_ = component;
            component->attachComponentChrome(this);
            relayoutChrome();
        }
        auto& cards = floatingCards_[tool];
        for (auto it = cardPositions.cbegin(); it != cardPositions.cend(); ++it) {
            cards[it.key()].position = it.value();
        }
        component->onFloatingCardsChanged = [this, tool]() { syncFloatingCards(tool); };
        syncFloatingCards(tool);
    }

    QSize fitComponentSize(const RippleOverlayRoot* component, QSize size) const {
        const auto minimum = component->componentMinimumSize();
        size = size.expandedTo(minimum);
        const qreal aspect = component->componentAspect();
        if (aspect > 0.0) {
            size.setWidth(qMax(size.width(), qCeil(minimum.height() * aspect)));
            size.setHeight(qRound(size.width() / aspect));
        }
        return size;
    }

    void refreshComponentMinimum(const QString& tool) {
        const auto component = components_.value(tool);
        if (!component) return;
        const auto size = fitComponentSize(component, component->size());
        const bool resized = size != component->size();
        if (resized) component->resize(size);
        if (selected_ == component) {
            frame_->componentMinimum = component->componentMinimumSize();
            frame_->setGeometry(component->geometry());
        }
        if (resized && onLayoutChanged) onLayoutChanged();
    }

    QRect componentGeometry(const QString& tool) const {
        if (const auto widget = components_.value(tool)) {
            return widget->geometry().translated(content()->pos());
        }
        return {};
    }

    QMap<QString, QPoint> floatingCardPositions(const QString& tool) const {
        QMap<QString, QPoint> positions;
        const auto cards = floatingCards_.constFind(tool);
        if (cards == floatingCards_.cend()) return positions;
        for (auto it = cards->cbegin(); it != cards->cend(); ++it) positions.insert(it.key(), it->position);
        return positions;
    }

    void removeComponent(const QString& tool) {
        const auto widget = components_.take(tool);
        if (!widget) return;
        widget->onFloatingCardsChanged = {};
        auto cards = floatingCards_.take(tool);
        for (const auto& card : cards) {
            if (!card.widget || card.widget->parentWidget() != content()) continue;
            if (floatingDrag_ == card.widget) finishFloatingDrag(false);
            card.widget->hide();
            card.widget->setProperty("bigScreenFloatingCard", false);
            card.widget->setParent(card.home);
        }
        if (selected_ == widget) selectComponent(nullptr);
        if (chromeComponent_ == widget) chromeComponent_.clear();
    }

    void applyLayers(const QVector<BigScreenComponent>& layers) {
        for (const auto& layer : layers) {
            if (const auto widget = components_.value(layer.tool)) widget->raise();
        }
        frame_->raise();
        raiseFloatingCards();
    }

    QSize requiredCanvasSize() const {
        if (components_.isEmpty()) return QSize(180, 120);
        QRect bounds;
        for (const auto& widget : components_) {
            if (widget) bounds = bounds.united(widget->geometry());
        }
        const auto margins = innerFrameMargins();
        return QSize(qMax(1, bounds.right() + 1) + margins.left() + margins.right(),
                     qMax(1, bounds.bottom() + 1) + margins.top() + margins.bottom());
    }

protected:
    int extraChromeWidth() const override { return chromeComponent_ ? chromeComponent_->componentChromeWidth() : 0; }
    bool contentControlAt(const QPoint& local, Qt::CursorShape* cursor) const override {
        if (auto* card = floatingCardWidget(content()->childAt(content()->mapFrom(this, local)))) {
            if (cursor) *cursor = card->cursor().shape();
            return true;
        }
        return frame_ && frame_->isVisible() && frame_->controlAt(frame_->mapFrom(this, local), cursor);
    }
    void layoutExtraChrome(const QRect& rect) override {
        if (chromeComponent_) chromeComponent_->layoutComponentChrome(rect);
    }
    bool extraChromeContains(const QPoint& local) const override {
        return chromeComponent_ && chromeComponent_->componentChromeContains(local);
    }
    void setExtraChromeVisible(bool visible) override {
        if (chromeComponent_) chromeComponent_->showComponentChrome(visible);
    }
    void onChromeVisualSync(bool shown, bool locked, bool transitioning) override {
        if (locked) {
            finishFloatingDrag(false);
            selectComponent(nullptr);
        }
        for (const auto& cards : std::as_const(floatingCards_)) {
            for (const auto& card : cards) {
                if (card.widget && card.widget->parentWidget() == content())
                    card.widget->setAttribute(Qt::WA_TransparentForMouseEvents, locked);
            }
        }
        if (chromeComponent_) chromeComponent_->syncComponentChrome(shown, locked, transitioning);
    }
    void onChromeAccentProgress(qreal progress) override {
        if (chromeComponent_) chromeComponent_->accentComponentChrome(progress);
    }
    bool eventFilter(QObject* watched, QEvent* event) override {
        const auto type = event->type();
        if (watched == content() && type == QEvent::Resize) placeFloatingCards();
        auto* widget = qobject_cast<QWidget*>(watched);
        if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick
            || type == QEvent::MouseButtonRelease || type == QEvent::MouseMove
            || type == QEvent::Hide || type == QEvent::UngrabMouse || type == QEvent::Resize) {
            if (auto* card = floatingCardWidget(widget)) {
                if (type == QEvent::Resize && card == widget) placeFloatingCards();
                if (handleFloatingCardMouse(card, event)) return true;
            }
        }
        // The inner selection grips win over the overlapping window resize strip.
        if (watched == frame_ && type != QEvent::MouseButtonDblClick) return false;
        if (watched == hostWindow() && isVisible()
            && (event->type() == QEvent::Move || event->type() == QEvent::Resize)) {
            saveGeometry_->start();
        }
        if (watched == hostWindow() && (event->type() == QEvent::WindowDeactivate
                                        || event->type() == QEvent::Hide)) {
            finishFloatingDrag(false);
            selectComponent(nullptr);
        }
        if ((type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick) && isVisible()) {
            if (chromeLocked()) return false;
            // QWindow receives the press before Qt routes it to the hit QWidget.
            if (!widget) return false;
            const auto* mouse = static_cast<QMouseEvent*>(event);
            const bool select = type == QEvent::MouseButtonDblClick && mouse->button() == Qt::LeftButton;
            if (widget == hostWindow() || widget == this || isAncestorOf(widget)) {
                const auto global = mouse->globalPosition().toPoint();
                const auto local = content()->mapFromGlobal(global);
                if (!chromeHandAt(mapFromGlobal(global)) && content()->rect().contains(local)) {
                    if (select) {
                        const auto layers = componentsAt(local);
                        if (!layers.isEmpty()) {
                            const auto index = layers.indexOf(selected_.data());
                            selectComponent(layers.at((index + 1) % layers.size()));
                            // One double-click selects one layer even if the event could bubble.
                            return true;
                        }
                    } else if (contentWantsMouse(local)) {
                        return false;
                    }
                }
            }
            selectComponent(nullptr);
            // This filter observes both widget and descendant input. Main-shell
            // handling will still receive its own mouse events normally.
            return false;
        }
        return widget && (widget == content() || content()->isAncestorOf(widget))
            ? RippleOverlayRoot::eventFilter(watched, event) : false;
    }

    bool contentWantsMouse(const QPoint& local) const override {
        if (floatingDrag_ || floatingCardWidget(content()->childAt(local))) return true;
        for (auto* child : content()->children()) {
            const auto* component = dynamic_cast<RippleOverlayRoot*>(child);
            if (component && component->isVisible() && component->geometry().contains(local)) return true;
        }
        return false;
    }

private:
    struct FloatingCard {
        QPointer<QWidget> widget;
        QPointer<QWidget> home;
        QPoint position;
    };

    // The card widgets are shared with standalone tools, but screen positions
    // belong to the screen layout and use its inner canvas coordinates.
    void syncFloatingCards(const QString& tool) {
        const auto component = components_.value(tool);
        if (!component) return;
        auto& cards = floatingCards_[tool];
        QSet<QString> active;
        for (const auto& item : component->screenFloatingCards()) {
            if (!item.widget || !item.home) continue;
            active.insert(item.id);
            if (!cards.contains(item.id)) {
                cards[item.id].position = component->mapTo(content(), item.anchor);
            }
            auto& card = cards[item.id];
            card.widget = item.widget;
            card.home = item.home;
            if (item.widget->parentWidget() != content()) {
                item.widget->setProperty("bigScreenFloatingCard", true);
                item.widget->setParent(content());
                item.widget->adjustSize();
                item.widget->setCursor(Qt::OpenHandCursor);
            }
            item.widget->setAttribute(Qt::WA_TransparentForMouseEvents, chromeLocked());
            item.widget->setVisible(item.visible);
        }
        for (auto it = cards.begin(); it != cards.end();) {
            if (active.contains(it.key())) {
                ++it;
            } else {
                if (it->widget && it->widget->parentWidget() == content()) {
                    it->widget->hide();
                    it->widget->setProperty("bigScreenFloatingCard", false);
                    it->widget->setParent(it->home);
                }
                it = cards.erase(it);
            }
        }
        placeFloatingCards();
        raiseFloatingCards();
    }

    QPoint clampFloatingCard(const QWidget* card, const QPoint& desired) const {
        constexpr int pad = 6;
        const auto area = content()->rect().adjusted(pad, pad, -pad, -pad);
        const int right = qMax(area.left(), area.right() - card->width() + 1);
        const int bottom = qMax(area.top(), area.bottom() - card->height() + 1);
        return {qBound(area.left(), desired.x(), right), qBound(area.top(), desired.y(), bottom)};
    }

    void placeFloatingCards() {
        for (const auto& cards : std::as_const(floatingCards_)) {
            for (const auto& card : cards) {
                if (card.widget && card.widget != floatingDrag_ && card.widget->parentWidget() == content())
                    card.widget->move(clampFloatingCard(card.widget, card.position));
            }
        }
    }

    QWidget* floatingCardWidget(QWidget* widget) const {
        if (chromeLocked() || widget == content()) return nullptr;
        while (widget && widget->parentWidget() != content()) widget = widget->parentWidget();
        return widget && widget->property("bigScreenFloatingCard").toBool() ? widget : nullptr;
    }

    void raiseFloatingCards() {
        const auto children = content()->children();
        for (auto* child : children) {
            auto* widget = qobject_cast<QWidget*>(child);
            if (widget && widget->property("bigScreenFloatingCard").toBool()) widget->raise();
        }
    }

    bool handleFloatingCardMouse(QWidget* card, QEvent* event) {
        switch (event->type()) {
        case QEvent::Hide:
        case QEvent::UngrabMouse:
            if (floatingDrag_ == card) finishFloatingDrag(false);
            return false;
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick: {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            if (mouse->button() != Qt::LeftButton) return false;
            selectComponent(nullptr);
            floatingDrag_ = card;
            floatingDragStart_ = card->pos();
            floatingDragOffset_ = card->mapFromGlobal(mouse->globalPosition().toPoint());
            card->setCursor(Qt::ClosedHandCursor);
            card->raise();
            card->grabMouse();
            return true;
        }
        case QEvent::MouseMove: {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            if (floatingDrag_ != card || !(mouse->buttons() & Qt::LeftButton)) return false;
            const auto position = content()->mapFromGlobal(mouse->globalPosition().toPoint()) - floatingDragOffset_;
            card->move(clampFloatingCard(card, position));
            return true;
        }
        case QEvent::MouseButtonRelease:
            if (floatingDrag_ != card || static_cast<QMouseEvent*>(event)->button() != Qt::LeftButton) return false;
            finishFloatingDrag(true);
            return true;
        default:
            return false;
        }
    }

    void finishFloatingDrag(bool save) {
        auto* widget = floatingDrag_.data();
        if (!widget) return;
        floatingDrag_.clear();
        if (QWidget::mouseGrabber() == widget) widget->releaseMouse();
        widget->setCursor(Qt::OpenHandCursor);
        if (save && widget->pos() != floatingDragStart_) {
            for (auto& cards : floatingCards_) {
                for (auto& card : cards) {
                    if (card.widget == widget) card.position = widget->pos();
                }
            }
            if (onLayoutChanged) onLayoutChanged();
        } else {
            placeFloatingCards();
        }
    }

    QList<RippleOverlayRoot*> componentsAt(const QPoint& local) const {
        QList<RippleOverlayRoot*> layers;
        const auto children = content()->children();
        for (auto it = children.crbegin(); it != children.crend(); ++it) {
            auto* component = dynamic_cast<RippleOverlayRoot*>(*it);
            if (component && component->isVisible() && component->geometry().contains(local)) layers.append(component);
        }
        return layers;
    }

    void selectComponent(RippleOverlayRoot* component) {
        if (selected_ == component) return;
        selected_ = component;
        if (component) {
            frame_->componentMinimum = component->componentMinimumSize();
            frame_->componentAspect = component->componentAspect();
            frame_->setGeometry(component->geometry());
            frame_->raise();
            raiseFloatingCards();
        }
        frame_->setVisible(component != nullptr);
#ifdef Q_OS_WIN
        if (component) {
            pointerDown_ = true;
            outsidePress_->start();
        } else {
            outsidePress_->stop();
        }
#endif
    }

#ifdef Q_OS_WIN
    QTimer* outsidePress_ = nullptr;
    bool pointerDown_ = false;
#endif
    ScreenSelectionFrame* frame_ = nullptr;
    QTimer* saveGeometry_ = nullptr;
    QMap<QString, QPointer<RippleOverlayRoot>> components_;
    QMap<QString, QMap<QString, FloatingCard>> floatingCards_;
    QPointer<QWidget> floatingDrag_;
    QPoint floatingDragStart_;
    QPoint floatingDragOffset_;
    QPointer<RippleOverlayRoot> selected_;
    QPointer<RippleOverlayRoot> chromeComponent_;
};

SharedOverlayShell* OverlayHostService::mergeShell(const QString& key) {
    if (auto it = screens_.find(key); it != screens_.end()) {
        return it->layout.components.isEmpty() ? nullptr : it->shell;
    }
    auto* s = slot(toolFromKey(key));
    return s && !s->embeddedRoot && s->shell && s->shell->hasMountedContent() ? s->shell : nullptr;
}

BigScreenLayout OverlayHostService::mergeLayout(const QString& key) {
    auto* window = mergeShell(key);
    if (!window) return {};
    if (auto it = screens_.find(key); it != screens_.end()) {
        auto layout = it->layout;
        layout.bounds = window->geometry();
        window->recordScreenChrome(layout);
        return layout;
    }
    auto layout = BigScreenLayout::create({});
    layout.bounds = window->geometry();
    auto* content = window->mountedRoot()->content();
    layout.components.append(BigScreenComponent{key,
        QRect(content->mapTo(window, QPoint{}), content->size())});
    return layout;
}

void OverlayHostService::selectMerge(const QString& key) {
    auto* window = mergeShell(key);
    if (merging_ || !window) return;
    if (mergeFirst_ == key) {
        window->mountedRoot()->setMergeSelected(false);
        mergeFirst_.clear();
        return;
    }
    if (mergeFirst_.isEmpty() || !mergeShell(mergeFirst_)) {
        mergeFirst_ = key;
        window->mountedRoot()->setMergeSelected(true);
        return;
    }

    const QString first = std::exchange(mergeFirst_, {});
    const QPointer<RippleOverlayRoot> firstRoot(mergeShell(first)->mountedRoot());
    const QPointer<RippleOverlayRoot> secondRoot(window->mountedRoot());
    merging_ = true;
    const auto transfer = [this, first, key, firstRoot, secondRoot]() {
        auto* a = mergeShell(first);
        auto* b = mergeShell(key);
        if (!a || !b || a->mountedRoot() != firstRoot || b->mountedRoot() != secondRoot) {
            if (a) a->mountedRoot()->setMergeSelected(false);
            if (b) b->mountedRoot()->setMergeSelected(false);
            merging_ = false;
            return;
        }
        const auto merged = combineBigScreens(mergeLayout(first), mergeLayout(key));
        if (merged.id.isEmpty()) {
            a->mountedRoot()->setMergeSelected(false);
            b->mountedRoot()->setMergeSelected(false);
            merging_ = false;
            return;
        }
        auto remaining = std::make_shared<int>(2);
        const auto finish = [this, first, key, merged, remaining, firstRoot, secondRoot]() {
            if (--*remaining != 0) return;
            auto* firstWindow = mergeShell(first);
            auto* secondWindow = mergeShell(key);
            if (firstWindow && secondWindow && firstWindow->mountedRoot() == firstRoot
                && secondWindow->mountedRoot() == secondRoot) {
                const auto previousFirst = screens_.take(first).shell;
                const auto previousSecond = screens_.take(key).shell;
                mountBigScreen(merged);
                if (previousFirst) previousFirst->deleteLater();
                if (previousSecond) previousSecond->deleteLater();
            } else {
                for (const auto& source : {first, key}) {
                    if (auto* survivor = mergeShell(source)) {
                        survivor->mountedRoot()->setMergeSelected(false);
                        survivor->show();
                    }
                }
            }
            merging_ = false;
        };
        for (auto* source : {a, b}) {
            auto completed = std::make_shared<bool>(false);
            const auto finishOnce = [completed, finish]() {
                if (!std::exchange(*completed, true)) finish();
            };
            QObject::connect(source, &QObject::destroyed, this, finishOnce);
            source->animateScreenTransfer(false, finishOnce);
        }
    };
    auto scheduled = std::make_shared<bool>(false);
    const auto afterSelection = [this, scheduled, transfer]() {
        if (!std::exchange(*scheduled, true)) {
            QTimer::singleShot(100, Qt::PreciseTimer, this, transfer);
        }
    };
    QObject::connect(secondRoot, &QObject::destroyed, this, afterSelection);
    secondRoot->setMergeSelected(true, afterSelection);
}

void OverlayHostService::mountBigScreen(BigScreenLayout layout) {
    if (layout.name.isEmpty()) {
        QStringList names;
        for (const auto& value : savedBigScreens()) names.append(BigScreenLayout::fromConfig(value).name);
        int number = 1;
        do { layout.name = QStringLiteral("大屏%1").arg(number++); }
        while (names.contains(layout.name));
    }
    auto* window = new SharedOverlayShell({});
    auto* root = new BigScreenRoot(window);
    const QString id = layout.id;
    window->setWindowTitle(layout.name);
    window->setOnClosed([this, id]() { closeBigScreen(id); });
    root->setOnClose([this, id]() { closeBigScreen(id); });
    if (!layout.components.isEmpty()) root->setOnMergeClicked([this, id]() { selectMerge(id); });
    // Attach directly since the new screen does not replace an existing root.
    window->mountNewRoot(root);
    window->setGeometry(layout.bounds);
    window->restoreScreenChrome(layout);
    for (auto& component : layout.components) {
        auto* widget = moveToScreen(toolFromKey(component.tool), id, root->content());
        if (widget) {
            root->addComponent(component.tool, widget, component.rect, component.cards);
            component.rect = root->componentGeometry(component.tool);
            component.cards = root->floatingCardPositions(component.tool);
        }
    }
    const auto required = root->requiredCanvasSize();
    // Leave a little room to edit a layout when component minimums force it to grow.
    constexpr int editRoom = 24;
    if (layout.bounds.width() < required.width()) layout.bounds.setWidth(required.width() + editRoom);
    if (layout.bounds.height() < required.height()) layout.bounds.setHeight(required.height() + editRoom);
    window->setMinimumSize(required);
    window->setGeometry(layout.bounds);
    window->restoreScreenChrome(layout);
    screens_.insert(id, ActiveScreen{layout, window});
    root->onLayoutChanged = [this, id, root]() {
        auto it = screens_.find(id);
        if (it == screens_.end()) return;
        for (auto& component : it->layout.components) {
            component.rect = root->componentGeometry(component.tool);
            component.cards = root->floatingCardPositions(component.tool);
        }
        it->layout.bounds = it->shell->geometry();
        it->shell->recordScreenChrome(it->layout);
        it->shell->setMinimumSize(root->requiredCanvasSize());
        saveBigScreen(it->layout);
    };
    window->setOnScreenChromeChanged([root]() {
        if (root->onLayoutChanged) root->onLayoutChanged();
    });
    saveBigScreen(layout);
    window->animateScreenTransfer(true);
}

void OverlayHostService::saveBigScreen(const BigScreenLayout& layout) {
    auto saved = savedBigScreens();
    for (auto& row : saved) {
        if (row.toMap().value(QStringLiteral("id")).toString() != layout.id) continue;
        row = layout.toConfig();
        writeConfigValue(QStringLiteral("overlay_big_screens"), saved);
        return;
    }
    saved.append(layout.toConfig());
    writeConfigValue(QStringLiteral("overlay_big_screens"), saved);
}

void OverlayHostService::refreshScreenComponentMinimum(OverlayToolId tool) {
    const auto screen = screens_.constFind(screenOwner(tool));
    if (screen == screens_.cend() || !screen->shell) return;
    if (auto* root = static_cast<BigScreenRoot*>(screen->shell->mountedRoot()))
        root->refreshComponentMinimum(toolKey(tool));
}

QVariantList OverlayHostService::bigScreenOverview() const {
    auto rows = savedBigScreens();
    for (auto& value : rows) {
        auto row = value.toMap();
        const auto layout = BigScreenLayout::fromConfig(row);
        const bool open = isBigScreenOpen(layout.id);
        QStringList busy;
        for (const auto& component : layout.components) {
            if (!open && isToolActive(toolFromKey(component.tool))) busy.append(component.tool);
        }
        row.insert(QStringLiteral("open"), open);
        row.insert(QStringLiteral("busy"), busy);
        value = row;
    }
    return rows;
}

bool OverlayHostService::editBigScreen(const QString& id, const QString& action,
                                       const std::function<bool(const QString&)>& openTool) {
    if (merging_) return false;
    if (id == QLatin1String("new") && action.startsWith(QLatin1String("create:"))) {
        auto layout = BigScreenLayout::create({});
        QStringList names;
        for (const auto& value : savedBigScreens()) names.append(BigScreenLayout::fromConfig(value).name);
        int number = 1;
        do { layout.name = QStringLiteral("大屏%1").arg(number++); } while (names.contains(layout.name));
        const auto* screen = QApplication::primaryScreen();
        const QPoint origin = screen ? screen->availableGeometry().topLeft() + QPoint(80, 80) : QPoint(80, 80);
        layout.bounds = QRect(origin, QSize(720, 480));
        for (const auto& tool : action.mid(7).split(QLatin1Char(','))) {
            if (!BigScreenLayout::supportsTool(tool) || layout.containsTool(tool)) continue;
            const int i = int(layout.components.size());
            layout.components.append({tool, QRect(18 + (i % 2) * 350, 46 + (i / 2) * 216, 334, 202)});
        }
        if (layout.components.isEmpty()) return false;
        saveBigScreen(layout);
        return true;
    }

    BigScreenLayout layout;
    for (const auto& row : savedBigScreens()) {
        const auto entry = BigScreenLayout::fromConfig(row);
        if (entry.id == id) { layout = entry; break; }
    }
    if (layout.id.isEmpty()) return false;
    if (action == QLatin1String("delete")) {
        if (isBigScreenOpen(id)) closeBigScreen(id);
        auto saved = savedBigScreens();
        for (qsizetype i = saved.size() - 1; i >= 0; --i) {
            if (saved[i].toMap().value(QStringLiteral("id")).toString() == id) saved.removeAt(i);
        }
        writeConfigValue(QStringLiteral("overlay_big_screens"), saved);
        return true;
    }
    auto active = screens_.find(id);
    BigScreenRoot* root = nullptr;
    if (active != screens_.end()) {
        if (active->shell->applyChromeCommand(action)) return true;
        root = static_cast<BigScreenRoot*>(active->shell->mountedRoot());
        layout = active->layout;
        layout.bounds = active->shell->geometry();
        active->shell->recordScreenChrome(layout);
        for (auto& component : layout.components) {
            component.rect = root->componentGeometry(component.tool);
            component.cards = root->floatingCardPositions(component.tool);
        }
    }
    if (action.startsWith(QLatin1String("add:"))) {
        const auto tool = action.mid(4);
        if (!BigScreenLayout::supportsTool(tool) || layout.containsTool(tool)) return false;
        QSize size(334, 202);
        RippleOverlayRoot* widget = nullptr;
        if (root) {
            const auto toolId = toolFromKey(tool);
            if (isToolActive(toolId)) return false;
            const QScopedValueRollback<bool> opening(openingScreen_, true);
            if (!openTool(tool) || !isToolActive(toolId)) return false;
            widget = moveToScreen(toolId, id, root->content());
            if (!widget) {
                teardown(toolId);
                return false;
            }
            size = root->fitComponentSize(widget, size);
        }

        // Use free space in the current canvas before growing it downwards.
        constexpr int gap = 12;
        const auto margins = RippleOverlayRoot::innerFrameMargins();
        const QPoint origin(margins.left() + gap, margins.top() + gap);
        QList<int> xs{origin.x()}, ys{origin.y()};
        for (const auto& component : layout.components) {
            xs.append(component.rect.right() + 1 + gap);
            ys.append(component.rect.bottom() + 1 + gap);
        }
        std::sort(xs.begin(), xs.end());
        std::sort(ys.begin(), ys.end());
        const QRect canvas = QRect(QPoint{}, layout.bounds.size()).marginsRemoved(margins);
        QRect added(QPoint(origin.x(), ys.last()), size);
        for (const int y : ys) {
            bool found = false;
            for (const int x : xs) {
                const QRect candidate(QPoint(x, y), size);
                if (!canvas.contains(candidate)) continue;
                if (std::any_of(layout.components.cbegin(), layout.components.cend(), [&](const auto& component) {
                    return candidate.intersects(component.rect);
                })) continue;
                added = candidate;
                found = true;
                break;
            }
            if (found) break;
        }
        if (root) {
            if (layout.components.isEmpty()) root->setOnMergeClicked([this, id]() { selectMerge(id); });
            root->addComponent(tool, widget, added);
            added = root->componentGeometry(tool);
            active->shell->restoreScreenChrome(layout);
            const auto required = root->requiredCanvasSize();
            active->shell->setMinimumSize(required);
            active->shell->resize(layout.bounds.size().expandedTo(required));
            layout.bounds = active->shell->geometry();
        } else {
            layout.bounds.setSize(layout.bounds.size().expandedTo(
                QSize(added.right() + 1 + margins.right(), added.bottom() + 1 + margins.bottom())));
        }
        layout.components.append({tool, added, root ? root->floatingCardPositions(tool) : QMap<QString, QPoint>{}});
    } else if (action.startsWith(QLatin1String("remove:"))) {
        const auto tool = action.mid(7);
        const auto component = std::find_if(layout.components.begin(), layout.components.end(),
            [&tool](const auto& item) { return item.tool == tool; });
        if (component == layout.components.end()) return false;
        layout.components.erase(component);
        if (root) {
            active->layout = layout;
            root->removeComponent(tool);
            closeScreenComponent(toolFromKey(tool), id);
            if (layout.components.isEmpty()) {
                if (mergeFirst_ == id) mergeFirst_.clear();
                root->setMergeSelected(false);
                root->setOnMergeClicked({});
            }
            root->relayoutChrome();
            active->shell->setMinimumSize(root->requiredCanvasSize());
            active->shell->recordScreenChrome(layout);
        }
    } else if (action.startsWith(QLatin1String("rename:"))) {
        const auto name = action.mid(7).trimmed();
        if (name.isEmpty() || name.size() > 48
            || std::any_of(name.cbegin(), name.cend(), [](QChar ch) { return ch.unicode() < 32; })) {
            return false;
        }
        layout.name = name;
    } else {
        const bool forward = action.startsWith(QLatin1String("forward:"));
        if (layout.locked || (!forward && !action.startsWith(QLatin1String("backward:")))) return false;
        const auto tool = action.mid(forward ? 8 : 9);
        int i = 0;
        while (i < layout.components.size() && layout.components[i].tool != tool) ++i;
        const int next = i + (forward ? 1 : -1);
        if (i >= layout.components.size() || next < 0 || next >= layout.components.size()) return false;
        layout.components.swapItemsAt(i, next);
    }
    if (active != screens_.end()) {
        active->layout = layout;
        active->shell->setWindowTitle(layout.name);
        root->applyLayers(layout.components);
    }
    saveBigScreen(layout);
    return true;
}

int OverlayHostService::bigScreenState(const QString& id) const {
    const auto it = screens_.constFind(id);
    if (it == screens_.cend() || !it->shell) return 0;
    return 1 | (it->shell->frameShown() ? 2 : 0)
             | (it->shell->locked() ? 4 : 0) | (it->shell->pinned() ? 8 : 0);
}

bool OverlayHostService::openBigScreen(const QString& id,
                                      const std::function<bool(const QString&)>& openTool) {
    if (merging_) return false;
    if (auto it = screens_.find(id); it != screens_.end()) {
        it->shell->show();
        it->shell->raise();
        return true;
    }
    for (const auto& item : savedBigScreens()) {
        auto layout = BigScreenLayout::fromConfig(item);
        if (layout.id != id || !layout.bounds.isValid()) continue;
        for (const auto& component : layout.components) {
            if (isToolActive(toolFromKey(component.tool))) return false;
        }
        QVector<OverlayToolId> opened;
        const QScopedValueRollback<bool> opening(openingScreen_, true);
        for (const auto& component : layout.components) {
            const auto tool = toolFromKey(component.tool);
            if (!openTool(component.tool) || !isToolActive(tool)) {
                for (const auto previous : opened) teardown(previous);
                return false;
            }
            opened.append(tool);
        }
        mountBigScreen(std::move(layout));
        return true;
    }
    return false;
}

void OverlayHostService::closeBigScreen(const QString& id) {
    if (!screens_.contains(id)) return;
    auto active = screens_.take(id);
    if (mergeFirst_ == id) mergeFirst_.clear();
    if (active.shell) {
        active.shell->setOnScreenChromeChanged({});
        active.layout.bounds = active.shell->geometry();
        active.shell->recordScreenChrome(active.layout);
        if (auto* root = dynamic_cast<BigScreenRoot*>(active.shell->mountedRoot())) {
            for (auto& component : active.layout.components) {
                component.rect = root->componentGeometry(component.tool);
                component.cards = root->floatingCardPositions(component.tool);
                root->removeComponent(component.tool);
            }
        }
    }
    saveBigScreen(active.layout);
    for (const auto& component : active.layout.components) closeScreenComponent(toolFromKey(component.tool), id);
    if (active.shell) {
        active.shell->hide();
        active.shell->deleteLater();
    }
}

} // namespace liveaio::tools
