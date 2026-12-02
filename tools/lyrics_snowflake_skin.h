#pragma once

#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <QtMath>
#include <array>
#include <cmath>

namespace liveaio::tools::lyrics {

class SnowflakeSkin {
public:
    void paintText(QPainter& painter, const QPainterPath& glyphs, int fontSize, qreal progress, qreal advance) {
        const auto bounds = glyphs.boundingRect();
        if (bounds.isEmpty()) return;
        const int height = qMax(1, qCeil(bounds.height()));
        if (fontSize != tileSize_ || height != tileHeight_) {
            tileSize_ = fontSize;
            tileHeight_ = height;
            rebuildTextures();
        }
        painter.setBrushOrigin(0, bounds.top());
        painter.strokePath(glyphs, QPen(QColor(39, 72, 116, 208), qMax(1.0, fontSize * 0.055),
                                        Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.fillPath(glyphs, base_);
        if (progress <= 0) return;
        if (progress >= advance) {
            painter.fillPath(glyphs, frost_);
            return;
        }
        const qreal front = qMin(progress, bounds.right());
        if (front <= bounds.left()) return;
        const qreal spread = qMin(fontSize * 0.92, (advance - progress) * 1.35);
        const qreal left = qMin(bounds.left(), front - spread);
        const qreal top = bounds.top();
        const qreal bottom = bounds.bottom();
        const qreal depth = bounds.height();
        QPainterPath coverage;
        coverage.moveTo(left, top);
        coverage.lineTo(front, top);
        coverage.lineTo(front, top + depth * 0.07);
        coverage.cubicTo(front - spread * 0.36, top + depth * 0.18,
                         front - spread * 0.75, top + depth * 0.48, front - spread, bottom);
        coverage.lineTo(left, bottom);
        coverage.closeSubpath();
        painter.save();
        painter.setClipPath(coverage, Qt::IntersectClip);
        painter.fillPath(glyphs, frost_);
        painter.restore();
    }

    void paintCat(QPainter& painter, QPointF anchor, qreal size, qint64 elapsed,
                  qint64 lineStart, const QString& line, qint64 sleepElapsed) {
        if (size <= 0) return;
        constexpr qint64 bounceMs = 560;
        const qreal phase = elapsed < 0 ? 1.0 : (elapsed % bounceMs) / qreal(bounceMs);
        constexpr qreal pi = 3.141592653589793;
        const qreal flight = qMin(1.0, phase / 0.73);
        const qreal rise = 4 * flight * (1 - flight);
        const qreal sway = elapsed < 0 ? 0 : std::sin((elapsed % (2 * bounceMs)) * pi / bounceMs);
        painter.save();
        painter.translate(anchor + QPointF(0, -size * 0.40 * rise));
        painter.scale(size, size);
        if (elapsed >= 0) paintTrail(painter, elapsed, rise);

        painter.save();
        painter.rotate(10 * sway);
        const auto& head = catOutline();
        const QColor ink(172, 191, 255);
        painter.strokePath(head, QPen(QColor(151, 165, 255, 25), 0.091, Qt::SolidLine,
                                      Qt::RoundCap, Qt::RoundJoin));
        painter.strokePath(head, QPen(ink, 0.058, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        // Only the head outline sways. The eyes read on one horizontal line.
        painter.restore();
        if (sleepElapsed >= 0) {
            paintSleepingFace(painter, ink);
        } else if (rise > 0.07) {
            painter.fillPath(faceForJump(elapsed / bounceMs, lineStart, line), ink);
        } else {
            paintRestingFace(painter, ink);
        }
        if (sleepElapsed >= 0) paintSleepMarks(painter, ink, sleepElapsed);
        painter.restore();
    }

private:
    static const QPainterPath& catOutline() {
        static const QPainterPath outline = [] {
            // Draw the slashes and parenthesis separately so the ink never
            // closes the ear tips or joins the cheeks to the chin.
            QPainterPath right;
            right.moveTo(0.120, -0.195);
            right.lineTo(0.184, -0.463);
            right.moveTo(0.285, -0.464);
            right.lineTo(0.346, -0.202);
            right.moveTo(0.423, -0.115);
            right.cubicTo(0.558, -0.052, 0.557, 0.166, 0.421, 0.228);

            QPainterPath head = right;
            head.addPath(QTransform::fromScale(-1, 1).map(right));
            head.moveTo(-0.036, -0.196);
            head.lineTo(0.036, -0.196);
            head.moveTo(-0.256, 0.273);
            head.lineTo(0.256, 0.273);
            return head;
        }();
        return outline;
    }

    // Overlapping marker passes leave angled ends and uneven pools of ink.
    static void paintMarkerPatch(QPainter& brush, QPointF point, qreal width, qreal height,
                                 int variant, const QColor& ink, const QColor& secondPass) {
        brush.save();
        brush.translate(point);
        brush.rotate((variant % 5 - 2) * 8);
        brush.scale(width, height);
        QPainterPath patch;
        patch.moveTo(-0.53, -0.13);
        patch.lineTo(-0.42, -0.40);
        patch.quadTo(-0.29, -0.53, -0.08, -0.40);
        patch.lineTo(0.30, -0.51 + (variant % 3) * 0.1);
        patch.lineTo(0.48, -0.29);
        patch.quadTo(0.59, -0.19, 0.43, 0.12);
        patch.lineTo(0.19, 0.31);
        patch.quadTo(-0.01, 0.56, -0.25, 0.35);
        patch.lineTo(-0.52, 0.21);
        patch.closeSubpath();
        brush.fillPath(patch, ink);
        brush.setClipPath(patch, Qt::IntersectClip);
        brush.setPen(QPen(secondPass, 0.24, Qt::SolidLine, Qt::FlatCap));
        brush.drawLine(QPointF(-0.45, 0.12), QPointF(0.40, -0.18));
        brush.restore();
    }

    void rebuildTextures() {
        constexpr qreal tileWidth = 4;
        constexpr qreal tileHeight = 1;
        const int width = qMax(1, 4 * tileSize_);
        QImage base(width, tileHeight_, QImage::Format_ARGB32_Premultiplied);
        base.fill(QColor(153, 214, 247));
        QPainter brush(&base);
        brush.setRenderHint(QPainter::Antialiasing);
        brush.scale(width / tileWidth, tileHeight_ / tileHeight);
        brush.setPen(Qt::NoPen);
        // Two soft curves give the blue base the folds of scooped ice cream.
        for (int layer = 0; layer < 2; ++layer) {
            const qreal y = layer == 0 ? 0.65 : 0.34;
            QPainterPath fold;
            fold.moveTo(0, y);
            for (int i = 0; i < 4; ++i) {
                const qreal x = i;
                const qreal lift = 0.12 + ((i + layer) % 3) * 0.035;
                fold.cubicTo(x + 0.26, y - lift, x + 0.33, y + lift, x + 0.65, y + 0.05);
                fold.quadTo(x + 0.86, y - 0.07, x + 1, y);
            }
            fold.lineTo(tileWidth, layer == 0 ? 1 : 0);
            fold.lineTo(0, layer == 0 ? 1 : 0);
            fold.closeSubpath();
            brush.fillPath(fold, layer == 0 ? QColor(94, 167, 234, 150) : QColor(203, 239, 254, 150));
        }
        for (int i = 0; i < 10; ++i) {
            const qreal x = (i + 0.55) * tileWidth / 10;
            const qreal y = 0.14 + ((i * 7 + 3) % 11) * 0.07;
            paintMarkerPatch(brush, QPointF(x, y), 0.16 + (i % 4) * 0.049, 0.082 + (i % 3) * 0.052,
                             i, QColor(201, 238, 255, 94), QColor(237, 252, 255, 95));
        }
        const QColor chips[]{QColor(248, 159, 185), QColor(204, 184, 251), QColor(255, 224, 132)};
        for (int i = 0; i < 11; ++i) {
            const qreal x = (i + 0.5) * tileWidth / 11;
            const qreal y = 0.14 + ((i * 5 + 1) % 9) * 0.09;
            brush.setBrush(chips[i % 3]);
            brush.drawPolygon(QPolygonF{QPointF(x - 0.066, y), QPointF(x - 0.025, y - 0.062),
                                       QPointF(x + 0.04, y - 0.04), QPointF(x + 0.067, y + 0.03),
                                       QPointF(x + 0.008, y + 0.067)});
        }
        brush.end();
        base_ = QBrush(base);

        QImage frost(width, tileHeight_, QImage::Format_ARGB32_Premultiplied);
        frost.fill(Qt::transparent);
        brush.begin(&frost);
        brush.setRenderHint(QPainter::Antialiasing);
        brush.scale(width / tileWidth, tileHeight_ / tileHeight);
        QPainterPath icing;
        icing.moveTo(0, 0);
        icing.lineTo(tileWidth, 0);
        icing.lineTo(tileWidth, 0.61);
        for (int i = 7; i >= 0; --i) {
            const qreal x = i * 0.5;
            const qreal bottom = 0.71 + (i % 3) * 0.045;
            icing.cubicTo(x + 0.29, 0.55, x + 0.31, bottom, x + 0.16, bottom);
            icing.quadTo(x + 0.07, bottom, x, 0.61);
        }
        icing.closeSubpath();
        brush.fillPath(icing, QColor(251, 253, 255));
        brush.setClipPath(icing);
        for (int i = 0; i < 13; ++i) {
            const qreal x = (i + 0.42) * tileWidth / 13;
            const qreal y = 0.12 + ((i * 5 + 2) % 11) * 0.044;
            paintMarkerPatch(brush, QPointF(x, y), 0.115 + (i % 4) * 0.028, 0.085 + (i % 3) * 0.031,
                             i, QColor(166, 218, 247, 224), QColor(115, 191, 235, 101));
        }
        brush.end();
        frost_ = QBrush(frost);
    }

    const QPainterPath& faceForJump(qint64 jump, qint64 lineStart, const QString& line) {
        static const auto faces = [] {
            constexpr std::array expressions{
                u">ω<", u"0 0", u"^ω^", u"o.o", u"O_O", u"-ω-", u"*.*", u"@_@", u"+_+", u"x_x",
                u"T_T", u"uωu", u"v.v", u"U_U", u"n_n", u"m_m", u"p_q", u"q_p", u"o_O", u"O_o",
                u">_o", u"o_<", u"^_o", u"o_^", u"._.", u";_;", u"~ω~", u"=ω=", u"#_#", u"x_o",
                u"o_x", u"V_V", u"Q_Q", u">o<", u"^o^", u"0o0", u"T.T", u"+o+", u"@o@", u"*o*",
                u"ↀωↀ", u"ↀoↀ", u"ↀω^", u"^ωↀ", u"◉ω◉", u"•ω•", u"✦ω✦", u"°ω°",
                u"ↀωo", u"oωↀ", u"◉o◉", u"◉ω^"
            };
            QFont marker(QStringLiteral("Consolas"));
            marker.setStyleHint(QFont::Monospace);
            marker.setBold(true);
            marker.setPixelSize(72);
            std::array<QPainterPath, expressions.size()> paths;
            for (size_t i = 0; i < paths.size(); ++i) {
                const auto* expression = expressions[i];
                auto& face = paths[i];
                // Give eyes fixed, separate positions so mixed glyphs stay level.
                addFaceGlyph(face, marker, expression[0], QPointF(-0.205, -0.028), 0.20, 0.238);
                addFaceGlyph(face, marker, expression[2], QPointF(0.205, -0.028), 0.20, 0.238);
                addFaceGlyph(face, marker, expression[1], QPointF(0, 0.10), 0.20, 0.14);
                if (expression[1] == u'ω') {
                    for (const qreal x : {-0.394, 0.319}) {
                        face.addRoundedRect(x, 0.050, 0.075, 0.020, 0.009, 0.009);
                        face.addRoundedRect(x, 0.103, 0.075, 0.020, 0.009, 0.009);
                    }
                }
                if (expression[0] == u'ↀ' || expression[2] == u'ↀ') {
                    const QPointF center(0.49, -0.32);
                    face.addPolygon(QPolygonF{center + QPointF(0, -0.093), center + QPointF(0.027, -0.025),
                                              center + QPointF(0.078, 0), center + QPointF(0.027, 0.025),
                                              center + QPointF(0, 0.093), center + QPointF(-0.027, 0.025),
                                              center + QPointF(-0.078, 0), center + QPointF(-0.027, -0.025)});
                }
            }
            return paths;
        }();
        if (jump != lastJump_ || lineStart != lastLineStart_ || line != lastLine_ || face_ < 0) {
            const int previous = face_;
            const int count = int(faces.size());
            face_ = QRandomGenerator::global()->bounded(count - (previous >= 0 ? 1 : 0));
            if (previous >= 0 && face_ >= previous) ++face_;
            lastJump_ = jump;
            lastLineStart_ = lineStart;
            lastLine_ = line;
        }
        return faces[face_];
    }

    static void addFaceGlyph(QPainterPath& face, const QFont& marker, char16_t symbol,
                             QPointF center, qreal width, qreal height) {
        if (symbol == u'ↀ') {
            QPainterPath eye;
            eye.addEllipse(center, width * 0.49, height * 0.5);
            QPainterPath opening;
            opening.addEllipse(center, width * 0.31, height * 0.34);
            face.addPath(eye.subtracted(opening));
            face.addRoundedRect(center.x() - 0.018, center.y() - height * 0.34, 0.036, height * 0.68, 0.014, 0.014);
            return;
        }
        QPainterPath glyph;
        glyph.addText(QPointF{}, marker, QString(QChar(symbol)));
        const auto bounds = glyph.boundingRect();
        if (bounds.isEmpty()) return;
        const qreal scale = qMin(0.0069, qMin(width / bounds.width(), height / bounds.height()));
        glyph.translate(-bounds.center());
        QTransform position;
        position.translate(center.x(), center.y());
        position.scale(scale, scale);
        face.addPath(position.map(glyph));
    }

    static void paintRestingFace(QPainter& painter, const QColor& ink) {
        painter.setPen(QPen(ink, 0.043, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        for (const qreal x : {-0.17, 0.17})
            painter.drawEllipse(QPointF(x, -0.037), 0.021, 0.021);
        QPainterPath smile;
        smile.moveTo(-0.066, 0.074);
        smile.quadTo(0, 0.153, 0.066, 0.074);
        painter.drawPath(smile);
    }

    static void paintSleepingFace(QPainter& painter, const QColor& ink) {
        painter.setPen(QPen(ink, 0.039, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        for (const qreal x : {-0.19, 0.15})
            painter.drawPolyline(QPolygonF{QPointF(x - 0.07, -0.085), QPointF(x - 0.018, 0.005),
                                            QPointF(x + 0.075, 0.005)});
        painter.drawLine(QPointF(-0.031, 0.13), QPointF(0.031, 0.13));
    }

    static void paintSleepMarks(QPainter& painter, QColor ink, qint64 elapsed) {
        constexpr int duration = 1450;
        constexpr int spacing = 455;
        for (int i = 0; i < 3; ++i) {
            const qint64 age = elapsed - i * spacing;
            if (age < 0) break;
            const qreal phase = (age % duration) / qreal(duration);
            ink.setAlphaF(qMin(1.0, phase * 9) * (1 - phase));
            painter.setPen(QPen(ink, 0.032, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            const qreal x = -0.29 + phase * 0.61;
            const qreal y = -0.59 - phase * 0.44;
            const qreal width = 0.115 + phase * 0.065;
            painter.drawPolyline(QPolygonF{QPointF(x, y), QPointF(x + width, y),
                                            QPointF(x, y + width), QPointF(x + width, y + width)});
        }
    }

    static qreal particleNoise(quint32 id, quint32 channel) {
        quint32 bits = id * 0x9e3779b9U + channel * 0x85ebca6bU;
        bits = (bits ^ (bits >> 16)) * 0x7feb352dU;
        bits = (bits ^ (bits >> 15)) * 0x846ca68bU;
        return (bits ^ (bits >> 16)) / qreal(0xffffffffU);
    }

    static const QPainterPath& trailSnowflake() {
        static const QPainterPath flake = [] {
            QPainterPath arm;
            arm.moveTo(0, 0);
            arm.lineTo(1.0, 0);
            arm.moveTo(0.85, -0.28);
            arm.lineTo(0.56, 0);
            arm.lineTo(0.85, 0.28);
            QPainterPath result;
            for (int i = 0; i < 6; ++i) {
                QTransform turn;
                turn.rotate(i * 60);
                result.addPath(turn.map(arm));
            }
            return result;
        }();
        return flake;
    }

    static void paintTrail(QPainter& painter, qint64 elapsed, qreal rise) {
        constexpr qint64 intervalMs = 22;
        constexpr qint64 maxLifetimeMs = 870;
        const qint64 first = qMax<qint64>(0, (elapsed - maxLifetimeMs) / intervalMs);
        const qint64 last = elapsed / intervalMs;
        const qreal beat = (elapsed % 3800) * (6.283185307179586 / 3800);
        for (qint64 emission = first; emission <= last; ++emission) {
            const auto id = quint32(emission);
            const qreal life = 520 + 350 * particleNoise(id, 1);
            const qreal age = (elapsed - emission * intervalMs - 20 * particleNoise(id, 2)) / life;
            if (age < 0 || age >= 1) continue;
            const qreal spread = age * age * (3 - 2 * age);
            const qreal speed = 2.35 + 1.15 * particleNoise(id, 3);
            const qreal x = -0.49 - speed * age;
            const qreal ripple = std::sin(beat * 2 - age * 6.8)
                               + 0.35 * std::sin(beat * 3 - age * 9.4);
            const qreal width = 0.055 + 0.66 * (1 - std::exp(-4.3 * age));
            const qreal height = (particleNoise(id, 4) * 2 - 1) * width;
            // A narrow start opens into the swaying folds of the cape.
            const qreal y = 0.035 - 0.25 * spread + height * (height > 0 ? 0.72 : 1.0)
                          + spread * (0.22 * ripple + 0.22 * rise);
            const qreal fade = 1 - age;
            const qreal appear = qMin(1.0, age * 24);
            const qreal brightness = 172 + 78 * particleNoise(id, 5);
            const int alpha = qRound(brightness * appear * fade * (0.58 + 0.42 * std::sqrt(fade)));
            const QColor snow(246, 251, 255, alpha);
            const QColor shadow(121, 154, 189, qRound(alpha * 0.55));
            const qreal scale = (0.36 + fade * 0.64) * (0.77 + 0.58 * particleNoise(id, 6));
            if (particleNoise(id, 7) > 0.80) {
                painter.save();
                painter.translate(x, y);
                painter.rotate(60 * particleNoise(id, 8) + 66 * age);
                painter.scale(0.13 * scale, 0.13 * scale);
                painter.strokePath(trailSnowflake().translated(0.10, 0.20),
                                   QPen(shadow, 0.29, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter.strokePath(trailSnowflake(), QPen(snow, 0.22, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter.restore();
            } else {
                const qreal radius = (0.030 + 0.036 * particleNoise(id, 8)) * scale;
                const qreal rim = radius + 0.012 * scale;
                painter.setPen(Qt::NoPen);
                painter.setBrush(shadow);
                painter.drawEllipse(QPointF(x + 0.012 * scale, y + 0.020 * scale), rim, rim);
                painter.setBrush(snow);
                painter.drawEllipse(QPointF(x, y), radius, radius);
            }
        }
    }

    int tileSize_ = 0;
    int tileHeight_ = 0;
    QBrush base_;
    QBrush frost_;
    QString lastLine_;
    qint64 lastLineStart_ = 0;
    qint64 lastJump_ = -1;
    int face_ = -1;
};

} // namespace liveaio::tools::lyrics
