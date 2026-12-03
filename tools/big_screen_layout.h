#pragma once

#include <QMap>
#include <QRect>
#include <QString>
#include <QUuid>
#include <QVariantMap>
#include <QVector>

namespace liveaio::tools {

struct BigScreenComponent {
    QString tool;
    QRect rect;
    QMap<QString, QPoint> cards{};
};

// Component rectangles are local to bounds. List order is back to front.
struct BigScreenLayout {
    QString id;
    QString name;
    QRect bounds;
    QVector<BigScreenComponent> components;
    bool frameShown = true;
    bool locked = false;
    bool pinned = false;

    static bool supportsTool(const QString& tool) {
        return tool == QLatin1String("danmu") || tool == QLatin1String("overtime")
            || tool == QLatin1String("leaf") || tool == QLatin1String("lyrics")
            || tool == QLatin1String("song_request");
    }

    bool containsTool(const QString& tool) const {
        for (const auto& component : components) {
            if (component.tool == tool) return true;
        }
        return false;
    }

    static BigScreenLayout create(const QString& name) {
        return {QUuid::createUuid().toString(QUuid::WithoutBraces), name, {}, {}};
    }

    static QVariantMap packRect(const QRect& rect) {
        return {{QStringLiteral("x"), rect.x()}, {QStringLiteral("y"), rect.y()},
                {QStringLiteral("w"), rect.width()}, {QStringLiteral("h"), rect.height()}};
    }

    static QRect unpackRect(const QVariant& value) {
        const auto map = value.toMap();
        return {map.value(QStringLiteral("x")).toInt(), map.value(QStringLiteral("y")).toInt(),
                map.value(QStringLiteral("w")).toInt(), map.value(QStringLiteral("h")).toInt()};
    }

    QVariantMap toConfig() const {
        QVariantList layers;
        for (const auto& component : components) {
            QVariantMap layer{{QStringLiteral("tool"), component.tool},
                              {QStringLiteral("rect"), packRect(component.rect)}};
            QVariantMap cards;
            for (auto it = component.cards.cbegin(); it != component.cards.cend(); ++it) {
                cards.insert(it.key(), QVariantMap{{QStringLiteral("x"), it.value().x()},
                                                   {QStringLiteral("y"), it.value().y()}});
            }
            if (!cards.isEmpty()) layer.insert(QStringLiteral("cards"), cards);
            layers.append(layer);
        }
        return {{QStringLiteral("id"), id}, {QStringLiteral("name"), name},
                {QStringLiteral("bounds"), packRect(bounds)}, {QStringLiteral("layers"), layers},
                {QStringLiteral("frameShown"), frameShown}, {QStringLiteral("locked"), locked},
                {QStringLiteral("pinned"), pinned}};
    }

    static BigScreenLayout fromConfig(const QVariant& value) {
        const auto map = value.toMap();
        BigScreenLayout layout;
        layout.id = map.value(QStringLiteral("id")).toString();
        layout.name = map.value(QStringLiteral("name")).toString().trimmed();
        layout.bounds = unpackRect(map.value(QStringLiteral("bounds")));
        layout.frameShown = map.value(QStringLiteral("frameShown"), true).toBool();
        layout.locked = map.value(QStringLiteral("locked"), false).toBool();
        layout.pinned = map.value(QStringLiteral("pinned"), false).toBool();
        for (const auto& layer : map.value(QStringLiteral("layers")).toList()) {
            const auto item = layer.toMap();
            const auto tool = item.value(QStringLiteral("tool")).toString();
            const auto rect = unpackRect(item.value(QStringLiteral("rect")));
            if (supportsTool(tool) && !layout.containsTool(tool) && rect.isValid()) {
                BigScreenComponent component{tool, rect};
                const auto cards = item.value(QStringLiteral("cards")).toMap();
                for (auto it = cards.cbegin(); it != cards.cend(); ++it) {
                    const auto point = it.value().toMap();
                    if (point.contains(QStringLiteral("x")) && point.contains(QStringLiteral("y"))) {
                        component.cards.insert(it.key(), QPoint(point.value(QStringLiteral("x")).toInt(),
                                                               point.value(QStringLiteral("y")).toInt()));
                    }
                }
                layout.components.append(component);
            }
        }
        return layout;
    }
};

// Order records which merge button was pressed first. Retain the screen with
// more components, and use the first press to break ties. Flatten both inputs.
inline BigScreenLayout combineBigScreens(const BigScreenLayout& first,
                                       const BigScreenLayout& second) {
    if (first.components.isEmpty() || second.components.isEmpty()
        || !first.bounds.isValid() || !second.bounds.isValid()) return {};
    for (const auto& component : second.components) {
        if (first.containsTool(component.tool)) return {};
    }
    const bool keepFirst = first.components.size() >= second.components.size();
    const auto& target = keepFirst ? first : second;
    const auto& source = keepFirst ? second : first;
    BigScreenLayout merged = target;
    merged.bounds = first.bounds.united(second.bounds);
    merged.components.clear();
    for (const auto* layout : {&target, &source}) {
        const QPoint offset = layout->bounds.topLeft() - merged.bounds.topLeft();
        for (auto component : layout->components) {
            component.rect.translate(offset);
            for (auto& position : component.cards) position += offset;
            merged.components.append(std::move(component));
        }
    }
    return merged;
}

} // namespace liveaio::tools
