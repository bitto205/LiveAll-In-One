#pragma once

#include <QRegularExpression>
#include <QString>
#include <QVector>
#include <algorithm>

namespace liveaio::tools::lyrics {

struct LyricWord {
    qint64 start;
    qint64 end;
    qsizetype textEnd;
};

struct LyricLine {
    qint64 start;
    QString text;
    QVector<LyricWord> words;
};

static QVector<LyricLine> parseLrc(const QString& text) {
    static const QRegularExpression stamp(QStringLiteral(R"(\[(\d{1,4}):([0-5]\d)(?:[.:](\d{1,3}))?\])"));
    static const QRegularExpression offset(QStringLiteral(R"(\[offset:\s*([+-]?\d+)\])"),
                                           QRegularExpression::CaseInsensitiveOption);
    const auto shift = offset.match(text).captured(1).toLongLong();
    QVector<LyricLine> result;
    for (QString line : text.split(QLatin1Char('\n'))) {
        line = line.trimmed();
        if (line.startsWith(QChar(0xfeff))) line.remove(0, 1);
        QVector<qint64> times;
        qsizetype cursor = 0;
        auto match = stamp.match(line, cursor, QRegularExpression::NormalMatch,
                                 QRegularExpression::AnchorAtOffsetMatchOption);
        while (match.hasMatch()) {
            const auto fraction = match.captured(3).leftJustified(3, QLatin1Char('0'));
            times.append(match.captured(1).toLongLong() * 60000 + match.captured(2).toInt() * 1000
                         + fraction.toInt() + shift);
            cursor = match.capturedEnd();
            match = stamp.match(line, cursor, QRegularExpression::NormalMatch,
                                QRegularExpression::AnchorAtOffsetMatchOption);
        }
        const auto body = line.mid(cursor).trimmed();
        for (const auto time : times) result.append({qMax<qint64>(0, time), body, {}});
    }
    std::stable_sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.start < b.start; });
    return result;
}

static QVector<LyricLine> parseTimedWords(const QString& text, bool relative = false) {
    static const QRegularExpression lineStamp(QStringLiteral(R"(^\[(\d+),\d+\])"));
    static const QRegularExpression yrcStamp(QStringLiteral(R"(\((\d+),(\d+),\d+\))"));
    static const QRegularExpression krcStamp(QStringLiteral(R"(<(\d+),(\d+),\d+>)"));
    const auto& wordStamp = relative ? krcStamp : yrcStamp;
    QVector<LyricLine> result;
    for (const auto& source : text.split(QLatin1Char('\n'))) {
        auto line = source.trimmed();
        if (line.startsWith(QChar(0xfeff))) line.remove(0, 1);
        const auto head = lineStamp.match(line);
        if (!head.hasMatch()) continue;
        LyricLine parsed{head.captured(1).toLongLong(), {}, {}};
        auto matches = wordStamp.globalMatch(line, head.capturedEnd());
        while (matches.hasNext()) {
            const auto word = matches.next();
            const auto end = matches.hasNext() ? matches.peekNext().capturedStart() : line.size();
            parsed.text += line.mid(word.capturedEnd(), end - word.capturedEnd());
            const auto start = word.captured(1).toLongLong() + (relative ? parsed.start : 0);
            parsed.words.append({start, start + word.captured(2).toLongLong(), parsed.text.size()});
        }
        if (!parsed.words.isEmpty()) result.append(std::move(parsed));
    }
    std::stable_sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.start < b.start; });
    return result;
}

static qsizetype lineAt(const QVector<LyricLine>& lines, qint64 time) {
    return std::upper_bound(lines.cbegin(), lines.cend(), time,
                            [](qint64 t, const LyricLine& line) { return t < line.start; }) - lines.cbegin() - 1;
}

} // namespace liveaio::tools::lyrics
