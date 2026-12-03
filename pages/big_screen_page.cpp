#include <QScrollBar>

namespace liveaio::pages {

class BigScreenPage final : public BasePage {
public:
    explicit BigScreenPage(QWidget* parent) : BasePage(parent) {
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(32, 24, 32, 28);
        auto* header = new QHBoxLayout;
        auto* title = new QLabel(QStringLiteral("大屏"), this);
        title->setObjectName(QStringLiteral("PageTitle"));
        header->addWidget(title);
        header->addStretch();
        auto* create = new OutlinedButton(QStringLiteral("新建大屏"), this);
        header->addWidget(create);
        layout->addLayout(header);
        editor_ = new QFrame(this);
        editor_->setObjectName(QStringLiteral("Card"));
        editorLayout_ = new QVBoxLayout(editor_);
        editorLayout_->setContentsMargins(20, 16, 20, 16);
        editor_->hide();
        layout->addWidget(editor_);
        status_ = new QLabel(this);
        status_->setWordWrap(true);
        status_->hide();
        layout->addWidget(status_);
        empty_ = new QLabel(QStringLiteral("在两个悬浮窗上依次点击合并按钮，或新建大屏。"), this);
        empty_->setObjectName(QStringLiteral("PageSubtitle"));
        empty_->setWordWrap(true);
        layout->addWidget(empty_);
        navigation_ = new QScrollArea(this);
        navigation_->setObjectName(QStringLiteral("SettingContent"));
        navigation_->setFrameShape(QFrame::NoFrame);
        navigation_->setWidgetResizable(true);
        navigation_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        navigation_->setFixedHeight(46 + navigation_->horizontalScrollBar()->sizeHint().height());
        auto* bar = new QWidget(navigation_);
        bar->setObjectName(QStringLiteral("SettingsSidebar"));
        tabButtons_ = new QHBoxLayout(bar);
        tabButtons_->setContentsMargins(8, 0, 8, 0);
        tabButtons_->setSpacing(0);
        navigation_->setWidget(bar);
        navigation_->hide();
        layout->addWidget(navigation_);
        tabs_ = new QStackedWidget(this);
        tabs_->hide();
        layout->addWidget(tabs_, 1);
        auto* poll = new QTimer(this);
        QObject::connect(poll, &QTimer::timeout, this, [this]() {
            if (isVisible()) refresh();
        });
        poll->start(400);
        QObject::connect(create, &QPushButton::clicked, this, [this]() { createScreen(); });
        refreshTheme();
        refresh();
    }

    void refreshTheme() override {
        status_->setStyleSheet(qssErrorLabel(13));
    }

protected:
    void showEvent(QShowEvent* event) override {
        BasePage::showEvent(event);
        refresh();
    }

private:
    static QList<QPair<QString, QString>> screenTools() {
        QList<QPair<QString, QString>> tools;
        for (const auto& tool : toolCatalog()) {
            if (tool.id != QLatin1String("memo")) tools.append({tool.id, tool.name});
        }
        tools.append({QStringLiteral("song_request"), QStringLiteral("点歌备忘")});
        return tools;
    }

    static QString toolName(const QString& id) {
        for (const auto& [key, name] : screenTools()) {
            if (key == id) return name;
        }
        return id;
    }

    void run(const QString& id, const QString& action) {
        const bool ok = ToolsPlugin::instance().overlayCommand(QStringLiteral("screen:") + id, action);
        status_->setText(QStringLiteral("操作未完成，请检查所需工具是否已在其他窗口运行。"));
        status_->setVisible(!ok);
        refresh();
    }

    void editInline(const QString& title) {
        while (auto* item = editorLayout_->takeAt(0)) {
            if (auto* widget = item->widget()) {
                widget->hide();
                widget->deleteLater();
            }
            delete item;
        }
        auto* label = new QLabel(title, editor_);
        label->setObjectName(QStringLiteral("PageSubtitle"));
        editorLayout_->addWidget(label);
        editor_->show();
    }

    OutlinedButton* editorActions(const QString& label, std::function<void()> apply) {
        auto* actions = new QWidget(editor_);
        auto* row = new QHBoxLayout(actions);
        row->setContentsMargins(0, 0, 0, 0);
        row->addStretch();
        auto* cancel = new OutlinedButton(QStringLiteral("取消"), actions);
        auto* confirm = new OutlinedButton(label, actions);
        row->addWidget(cancel);
        row->addWidget(confirm);
        editorLayout_->addWidget(actions);
        QObject::connect(cancel, &QPushButton::clicked, editor_, [this]() { editor_->hide(); });
        QObject::connect(confirm, &QPushButton::clicked, editor_, [this, apply = std::move(apply)]() {
            editor_->hide();
            apply();
        });
        return confirm;
    }

    void createScreen() {
        editInline(QStringLiteral("选择大屏组件"));
        auto* options = new QWidget(editor_);
        auto* row = new QHBoxLayout(options);
        row->setContentsMargins(0, 0, 0, 0);
        QVector<QPair<QString, OutlinedButton*>> choices;
        for (const auto& [id, name] : screenTools()) {
            auto* choice = new OutlinedButton(name, options);
            choice->setCheckable(true);
            choices.append({id, choice});
            row->addWidget(choice);
        }
        row->addStretch();
        editorLayout_->addWidget(options);
        auto* confirm = editorActions(QStringLiteral("创建"), [this, choices]() {
            QStringList tools;
            for (const auto& choice : choices) {
                if (choice.second->isChecked()) tools.append(choice.first);
            }
            run(QStringLiteral("new"), QStringLiteral("create:") + tools.join(QLatin1Char(',')));
        });
        confirm->setEnabled(false);
        for (const auto& choice : choices) {
            auto* button = choice.second;
            QObject::connect(button, &QPushButton::toggled, confirm, [choices, confirm, button](bool checked) {
                button->setVariant(checked ? liveaio::util::ControlVariant::Accent
                                           : liveaio::util::ControlVariant::Outlined);
                confirm->setEnabled(std::any_of(choices.cbegin(), choices.cend(), [](const auto& item) {
                    return item.second->isChecked();
                }));
            });
        }
    }

    void showAddTools(QWidget* anchor, const QString& id, const QJsonArray& existing, bool open) {
        auto* popup = dynamic_cast<liveaio::util::DropPopup*>(
            anchor->findChild<QFrame*>(QStringLiteral("BigScreenToolPicker"), Qt::FindDirectChildrenOnly));
        if (!popup) {
            popup = new liveaio::util::DropPopup(anchor);
            popup->setObjectName(QStringLiteral("BigScreenToolPicker"));
        }
        if (popup->isVisible()) {
            popup->hide();
            return;
        }
        QStringList options;
        QStringList disabled;
        QHash<QString, QString> ids;
        for (const auto& [tool, name] : screenTools()) {
            if (existing.contains(QJsonValue(tool))) continue;
            QString label = name;
            if (open && ToolsPlugin::instance().overlayState(tool) != 0) {
                label += QStringLiteral("（运行中）");
                disabled.append(label);
            }
            options.append(label);
            ids.insert(label, tool);
        }
        popup->openAt(anchor, options, {}, [this, id, ids](const QString& label) {
            run(id, QStringLiteral("add:") + ids.value(label));
        }, qMax(anchor->width(), 146), disabled);
    }

    void refresh() {
        QJsonArray rows;
        for (const auto& value : ToolsPlugin::instance().bigScreens()) {
            auto row = value.toObject();
            if (row.value(QStringLiteral("id")).toString().isEmpty()) continue;
            row.remove(QStringLiteral("bounds"));
            QJsonArray tools;
            for (const auto& layer : row.value(QStringLiteral("layers")).toArray()) {
                tools.append(layer.toObject().value(QStringLiteral("tool")));
            }
            row.insert(QStringLiteral("layers"), tools);
            rows.append(row);
        }
        if (rows == rendered_) return;
        rendered_ = rows;
        const int lastIndex = tabs_->currentIndex();
        const QString previous = tabs_->currentWidget()
            ? tabs_->currentWidget()->property("screenId").toString() : QString{};
        while (tabs_->count()) {
            auto* page = tabs_->widget(0);
            tabs_->removeWidget(page);
            page->hide();
            page->deleteLater();
        }
        while (auto* item = tabButtons_->takeAt(0)) {
            if (auto* widget = item->widget()) {
                widget->hide();
                widget->deleteLater();
            }
            delete item;
        }
        navButtons_.clear();
        int selected = -1;
        for (const auto& value : rows) {
            const auto row = value.toObject();
            const auto id = row.value(QStringLiteral("id")).toString();
            const auto name = row.value(QStringLiteral("name")).toString();
            const bool open = row.value(QStringLiteral("open")).toBool();
            const bool locked = row.value(QStringLiteral("locked")).toBool();
            const auto layers = row.value(QStringLiteral("layers")).toArray();
            auto* tab = new QWidget(tabs_);
            tab->setProperty("screenId", id);
            auto* body = new QVBoxLayout(tab);
            auto* controls = new QHBoxLayout;
            auto* add = new OutlinedButton(QStringLiteral("添加工具"), tab);
            add->setEnabled(std::any_of(toolCatalog().cbegin(), toolCatalog().cend(), [&layers](const auto& tool) {
                return tool.id != QLatin1String("memo") && !layers.contains(QJsonValue(tool.id));
            }));
            controls->addWidget(add);
            QObject::connect(add, &QPushButton::clicked, this, [this, add, id, layers, open]() {
                showAddTools(add, id, layers, open);
            });
            auto* rename = new OutlinedButton(QStringLiteral("重命名"), tab);
            controls->addWidget(rename);
            auto* remove = new OutlinedButton(QStringLiteral("删除"), tab);
            controls->addWidget(remove);
            controls->addStretch();
            auto* toggle = new OutlinedButton(open ? QStringLiteral("关闭") : QStringLiteral("打开"), tab);
            if (open) toggle->setVariant(liveaio::util::ControlVariant::Danger);
            controls->addWidget(toggle);
            body->addLayout(controls);
            QObject::connect(rename, &QPushButton::clicked, this, [this, id, name]() {
                editInline(QStringLiteral("重命名大屏"));
                auto* input = new QLineEdit(name, editor_);
                input->setMaxLength(48);
                editorLayout_->addWidget(input);
                auto* confirm = editorActions(QStringLiteral("确定"), [this, id, input]() {
                    run(id, QStringLiteral("rename:") + input->text().trimmed());
                });
                QObject::connect(input, &QLineEdit::textChanged, confirm, [confirm](const QString& text) {
                    confirm->setEnabled(!text.trimmed().isEmpty());
                });
                QObject::connect(input, &QLineEdit::returnPressed, confirm, &QPushButton::click);
                input->selectAll();
                input->setFocus();
            });
            QObject::connect(remove, &QPushButton::clicked, this, [this, id, name]() {
                editInline(QStringLiteral("删除「%1」的布局？正在运行的大屏也会关闭。").arg(name));
                editorActions(QStringLiteral("删除"), [this, id]() { run(id, QStringLiteral("delete")); })
                    ->setVariant(liveaio::util::ControlVariant::Danger);
            });
            QObject::connect(toggle, &QPushButton::clicked, this, [this, id, open]() {
                run(id, open ? QStringLiteral("close") : QStringLiteral("open"));
            });
            QStringList busy;
            for (const auto& tool : row.value(QStringLiteral("busy")).toArray()) busy.append(toolName(tool.toString()));
            if (!open && !busy.isEmpty()) {
                toggle->setEnabled(false);
                auto* reason = new QLabel(QStringLiteral("正在其他窗口中运行：%1").arg(busy.join(QStringLiteral("、"))), tab);
                reason->setObjectName(QStringLiteral("PageSubtitle"));
                reason->setWordWrap(true);
                body->addWidget(reason);
            }
            QString instructions = QStringLiteral("双击组件可调整位置和大小，重叠时再次双击可切换图层。小卡片可在大屏内直接拖动。");
            if (locked) instructions = QStringLiteral("大屏已锁定。解锁后可移动小卡片或调整组件布局。");
            else if (layers.isEmpty()) instructions = QStringLiteral("点击「添加工具」加入组件。");
            auto* hint = new QLabel(instructions, tab);
            hint->setObjectName(QStringLiteral("PageSubtitle"));
            hint->setWordWrap(true);
            body->addWidget(hint);
            for (int i = int(layers.size()) - 1; i >= 0; --i) {
                const auto tool = layers[i].toString();
                auto* card = new QFrame(tab);
                card->setObjectName(QStringLiteral("Card"));
                auto* line = new QHBoxLayout(card);
                line->setContentsMargins(20, 16, 20, 16);
                line->addWidget(new QLabel(toolName(tool), card));
                line->addStretch();
                auto* up = new OutlinedButton(QStringLiteral("上移一层"), card);
                auto* down = new OutlinedButton(QStringLiteral("下移一层"), card);
                up->setEnabled(!locked && i + 1 < layers.size());
                down->setEnabled(!locked && i > 0);
                line->addWidget(up);
                line->addWidget(down);
                auto* removeTool = new OutlinedButton(QStringLiteral("移除"), card);
                removeTool->setVariant(liveaio::util::ControlVariant::Danger);
                removeTool->setAccessibleName(QStringLiteral("移除%1").arg(toolName(tool)));
                line->addWidget(removeTool);
                QObject::connect(removeTool, &QPushButton::clicked, this, [this, id, tool]() {
                    run(id, QStringLiteral("remove:") + tool);
                });
                QObject::connect(up, &QPushButton::clicked, this, [this, id, tool]() {
                    run(id, QStringLiteral("forward:") + tool);
                });
                QObject::connect(down, &QPushButton::clicked, this, [this, id, tool]() {
                    run(id, QStringLiteral("backward:") + tool);
                });
                body->addWidget(card);
            }
            body->addStretch();
            const int index = tabs_->addWidget(tab);
            auto* nav = new SettingNavBtn(name, navigation_->widget());
            tabButtons_->addWidget(nav);
            navButtons_.append(nav);
            QObject::connect(nav, &QPushButton::clicked, this, [this, index]() { selectTab(index); });
            if (id == previous) selected = index;
        }
        tabButtons_->addStretch();
        empty_->setVisible(rows.isEmpty());
        tabs_->setVisible(!rows.isEmpty());
        navigation_->setVisible(!rows.isEmpty());
        if (tabs_->count()) selectTab(selected >= 0 ? selected : qBound(0, lastIndex, tabs_->count() - 1));
    }

    void selectTab(int index) {
        tabs_->setCurrentIndex(index);
        for (int i = 0; i < navButtons_.size(); ++i) navButtons_[i]->setActive(i == index);
        navigation_->ensureWidgetVisible(navButtons_[index], 8, 0);
    }

    QScrollArea* navigation_ = nullptr;
    QFrame* editor_ = nullptr;
    QVBoxLayout* editorLayout_ = nullptr;
    QHBoxLayout* tabButtons_ = nullptr;
    QVector<SettingNavBtn*> navButtons_;
    QStackedWidget* tabs_ = nullptr;
    QLabel* empty_ = nullptr;
    QLabel* status_ = nullptr;
    QJsonArray rendered_;
};

} // namespace liveaio::pages
