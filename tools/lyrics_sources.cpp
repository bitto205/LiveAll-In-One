#include <QNetworkAccessManager>
#include <QNetworkReply>

namespace liveaio::tools::lyrics {

enum class Player { Auto, QQ, NetEase, Kugou };

struct Track {
    QString title;
    QString artist;
    QString album;
    QString neteaseId;
    qint64 duration = 0;
    Player player = Player::Auto;
};

struct LyricsData {
    QVector<LyricLine> main;
    QVector<LyricLine> translation;
    QString source;
};

static LyricsData decodeKrc(const QByteArray& encoded) {
    auto packet = QByteArray::fromBase64(encoded);
    // Cap the input to also bound the maximum expansion of untrusted zlib data.
    if (!packet.startsWith("krc1") || packet.size() <= 4 || packet.size() > 24 * 1024) return {};
    constexpr unsigned char mask[] = {0x40, 0x47, 0x61, 0x77, 0x5e, 0x32, 0x74, 0x47,
                                      0x51, 0x36, 0x31, 0x2d, 0xce, 0xd2, 0x6e, 0x69};
    // Qt's zlib wrapper accepts a big-endian initial allocation hint before the stream.
    packet.replace(0, 4, QByteArray("\0\1\0\0", 4));
    for (qsizetype i = 4; i < packet.size(); ++i) packet[i] = char(uchar(packet[i]) ^ mask[(i - 4) % sizeof(mask)]);
    const auto decoded = QString::fromUtf8(qUncompress(packet));
    LyricsData result{parseTimedWords(decoded, true), {}, QStringLiteral("酷狗音乐")};
    static const QRegularExpression language(QStringLiteral(R"(\[language:([^\]]+)\])"));
    const auto json = QByteArray::fromBase64(language.match(decoded).captured(1).toUtf8());
    const auto content = QJsonDocument::fromJson(json).object().value("content").toArray();
    for (const auto& item : content) {
        const auto entry = item.toObject();
        if (entry.value("type").toInt() != 1) continue;
        const auto rows = entry.value("lyricContent").toArray();
        if (rows.size() != result.main.size()) break;
        for (qsizetype i = 0; i < rows.size(); ++i) {
            QString text;
            for (const auto& segment : rows.at(i).toArray()) text += segment.toString();
            result.translation.append({result.main.at(i).start, text, {}});
        }
        break;
    }
    return result;
}

static QString normalized(QString text) {
    static const QRegularExpression separators(QStringLiteral(R"([\p{P}\p{Z}\s]+)"));
    return text.normalized(QString::NormalizationForm_KC).toCaseFolded().remove(separators);
}

static int matchScore(const Track& track, const QString& title, const QString& artist,
                      const QString& album, qint64 duration) {
    const auto titleKey = normalized(track.title);
    if (titleKey.isEmpty() || titleKey != normalized(title)) return -1;
    const auto expectedArtist = normalized(track.artist);
    const auto actualArtist = normalized(artist);
    if (!expectedArtist.isEmpty() && !actualArtist.isEmpty()
        && !actualArtist.contains(expectedArtist) && !expectedArtist.contains(actualArtist)) return -1;
    if (track.duration > 0 && duration > 0 && qAbs(track.duration - duration) > 12000) return -1;
    return (expectedArtist == actualArtist ? 25 : 0)
        + (!track.album.isEmpty() && normalized(track.album) == normalized(album) ? 10 : 0)
        + (track.duration > 0 && duration > 0 ? 12 - int(qAbs(track.duration - duration) / 1000) : 0);
}

static QString fieldId(const QJsonValue& value) {
    return value.isString() ? value.toString() : (value.isDouble() ? QString::number(value.toInteger()) : QString{});
}

static QString artistNames(const QJsonArray& array) {
    QStringList names;
    for (const auto& row : array) names.append(row.toObject().value(QStringLiteral("name")).toString());
    return names.join(QLatin1Char('/'));
}

class LyricsLookup final : public QObject {
public:
    explicit LyricsLookup(QObject* parent) : QObject(parent), network_(this) {}

    void cancel() {
        ++generation_;
        completion_ = {};
        if (reply_) reply_->abort();
    }

    void search(const Track& track, std::function<void(LyricsData)> completion) {
        cancel();
        track_ = track;
        completion_ = std::move(completion);
        sources_ = {Player::NetEase, Player::QQ, Player::Kugou, Player::Auto};
        if (track.player != Player::Auto) {
            sources_.removeAll(track.player);
            sources_.prepend(track.player);
        }
        next();
    }

private:
    using Query = QList<QPair<QString, QString>>;
    using Response = std::function<void(const QJsonDocument&)>;

    void request(const QString& endpoint, const Query& fields, Response consume, const QByteArray& referer = {}) {
        QUrl url(endpoint);
        QByteArray query;
        for (const auto& [name, value] : fields) {
            if (!query.isEmpty()) query += '&';
            query += QUrl::toPercentEncoding(name) + '=' + QUrl::toPercentEncoding(value);
        }
        url.setQuery(QString::fromLatin1(query), QUrl::StrictMode);
        QNetworkRequest request(url);
        request.setTransferTimeout(3500);
        request.setRawHeader("User-Agent", "LiveAIO Lyrics/1.0");
        if (!referer.isEmpty()) request.setRawHeader("Referer", referer);
        auto* reply = network_.get(request);
        reply_ = reply;
        QObject::connect(reply, &QNetworkReply::finished, this, [this, reply, token = generation_, consume]() {
            if (reply_ == reply) reply_.clear();
            reply->deleteLater();
            if (token != generation_) return;
            if (reply->error() != QNetworkReply::NoError || reply->bytesAvailable() > 1024 * 1024) {
                consume({});
                return;
            }
            const auto body = reply->readAll();
            const auto document = QJsonDocument::fromJson(body);
            consume(document);
        });
    }

    void next() {
        if (sources_.isEmpty()) { finish({}); return; }
        switch (sources_.takeFirst()) {
        case Player::NetEase: neteaseSearch(); break;
        case Player::QQ: qqSearch(); break;
        case Player::Kugou: kugouSearch(); break;
        case Player::Auto: lrclibSearch(); break;
        }
    }

    void finish(LyricsData result) {
        auto done = std::exchange(completion_, {});
        if (done) done(std::move(result));
    }

    void deliver(const QString& raw, const QString& translation, const QString& source, const QString& words = {}) {
        auto main = parseTimedWords(words);
        if (main.isEmpty()) main = parseLrc(raw);
        if (main.isEmpty()) { next(); return; }
        finish({std::move(main), parseLrc(translation), source});
    }

    QString keyword() const { return (track_.title + QLatin1Char(' ') + track_.artist).trimmed(); }

    void neteaseSearch() {
        if (!track_.neteaseId.isEmpty()) { neteaseLyrics(track_.neteaseId); return; }
        request(QStringLiteral("https://music.163.com/api/search/get"),
                {{"s", keyword()}, {"type", "1"}, {"limit", "8"}, {"offset", "0"}}, [this](const auto& doc) {
            QString id;
            int best = -1;
            for (const auto& value : doc.object().value("result").toObject().value("songs").toArray()) {
                const auto song = value.toObject();
                const auto score = matchScore(track_, song.value("name").toString(), artistNames(song.value("artists").toArray()),
                                              song.value("album").toObject().value("name").toString(), song.value("duration").toInteger());
                if (score > best) { best = score; id = fieldId(song.value("id")); }
            }
            if (id.isEmpty()) next(); else neteaseLyrics(id);
        }, "https://music.163.com/");
    }

    void neteaseLyrics(const QString& id, bool wordTiming = true) {
        const auto endpoint = wordTiming ? QStringLiteral("https://music.163.com/api/song/lyric/v1")
                                         : QStringLiteral("https://music.163.com/api/song/lyric");
        request(endpoint, {{"id", id}, {"lv", "-1"}, {"tv", "-1"}, {"yv", "-1"}}, [this, id, wordTiming](const auto& doc) {
            const auto result = doc.object();
            const auto lyric = [&](const QString& key) { return result.value(key).toObject().value("lyric").toString(); };
            const auto raw = lyric("lrc");
            const auto words = lyric("yrc");
            if (wordTiming && raw.isEmpty() && words.isEmpty()) { neteaseLyrics(id, false); return; }
            deliver(raw, lyric("tlyric"), QStringLiteral("网易云音乐"), words);
        }, "https://music.163.com/");
    }

    void qqSearch() {
        const QJsonObject parameters{{"search_type", 0}, {"query", keyword()}, {"page_num", 1}, {"num_per_page", 8}};
        const QJsonObject call{{"module", "music.search.SearchCgiService"},
                               {"method", "DoSearchForQQMusicDesktop"}, {"param", parameters}};
        const QJsonObject payload{{"search", call}};
        request(QStringLiteral("https://u.y.qq.com/cgi-bin/musicu.fcg"),
                {{"format", "json"}, {"data", QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact))}},
                [this](const auto& doc) {
            const auto data = doc.object().value("search").toObject().value("data").toObject();
            const auto songs = data.value("body").toObject().value("song").toObject().value("list").toArray();
            QString mid;
            int best = -1;
            for (const auto& value : songs) {
                const auto song = value.toObject();
                const auto score = matchScore(track_, song.value("title").toString(), artistNames(song.value("singer").toArray()),
                                              song.value("album").toObject().value("name").toString(), song.value("interval").toInteger() * 1000);
                if (score > best) { best = score; mid = song.value("mid").toString(); }
            }
            if (mid.isEmpty()) { next(); return; }
            request(QStringLiteral("https://c.y.qq.com/lyric/fcgi-bin/fcg_query_lyric_new.fcg"),
                    {{"songmid", mid}, {"format", "json"}, {"nobase64", "1"}, {"g_tk", "5381"},
                     {"inCharset", "utf8"}, {"outCharset", "utf-8"}}, [this](const auto& lyrics) {
                const auto unpack = [](QString value) {
                    if (!value.contains(QLatin1Char('['))) value = QString::fromUtf8(QByteArray::fromBase64(value.toUtf8()));
                    return value.replace(QStringLiteral("&#10;"), QStringLiteral("\n"))
                        .replace(QStringLiteral("&#13;"), QString()).replace(QStringLiteral("&amp;"), QStringLiteral("&"));
                };
                const auto values = lyrics.object();
                const auto raw = unpack(values.value("lyric").toString());
                const auto translated = unpack(values.value("trans").toString());
                deliver(raw, translated, QStringLiteral("QQ 音乐"));
            }, "https://y.qq.com/portal/player.html");
        }, "https://y.qq.com/");
    }

    void kugouSearch() {
        request(QStringLiteral("https://mobileservice.kugou.com/api/v3/search/song"),
                {{"keyword", keyword()}, {"page", "1"}, {"pagesize", "8"}}, [this](const auto& doc) {
            QString hash;
            int best = -1;
            for (const auto& value : doc.object().value("data").toObject().value("info").toArray()) {
                const auto song = value.toObject();
                const auto score = matchScore(track_, song.value("songname").toString(), song.value("singername").toString(),
                                              song.value("album_name").toString(), song.value("duration").toInteger() * 1000);
                if (score > best) { best = score; hash = song.value("hash").toString(); }
            }
            if (hash.isEmpty()) { next(); return; }
            request(QStringLiteral("https://lyrics.kugou.com/search"),
                    {{"hash", hash}, {"keyword", keyword()}, {"ver", "1"}, {"man", "yes"}, {"client", "pc"}},
                    [this](const auto& candidates) {
                const auto rows = candidates.object().value("candidates").toArray();
                if (rows.isEmpty()) { next(); return; }
                const auto first = rows.first().toObject();
                const auto id = fieldId(first.value("id"));
                const auto key = first.value("accesskey").toString();
                if (id.isEmpty() || key.isEmpty()) { next(); return; }
                kugouLyrics(id, key, true);
            });
        });
    }

    void kugouLyrics(const QString& id, const QString& key, bool wordTiming) {
        request(QStringLiteral("https://lyrics.kugou.com/download"),
                {{"id", id}, {"accesskey", key}, {"ver", "1"}, {"client", "pc"},
                 {"fmt", wordTiming ? QStringLiteral("krc") : QStringLiteral("lrc")}, {"charset", "utf8"}},
                [this, id, key, wordTiming](const auto& file) {
            const auto encoded = file.object().value("content").toString().toUtf8();
            const auto raw = QString::fromUtf8(QByteArray::fromBase64(encoded));
            if (wordTiming) {
                auto parsed = decodeKrc(encoded);
                if (!parsed.main.isEmpty()) { finish(std::move(parsed)); return; }
                if (parseLrc(raw).isEmpty()) { kugouLyrics(id, key, false); return; }
            }
            deliver(raw, {}, QStringLiteral("酷狗音乐"));
        });
    }

    void lrclibSearch() {
        request(QStringLiteral("https://lrclib.net/api/search"), {{"track_name", track_.title}, {"artist_name", track_.artist}},
                [this](const auto& doc) {
            QString lrc;
            int best = -1;
            for (const auto& value : doc.array()) {
                const auto row = value.toObject();
                const auto synced = row.value("syncedLyrics").toString();
                if (synced.isEmpty()) continue;
                const auto score = matchScore(track_, row.value("trackName").toString(), row.value("artistName").toString(),
                                              row.value("albumName").toString(), qRound64(row.value("duration").toDouble() * 1000));
                if (score > best) { best = score; lrc = synced; }
            }
            deliver(lrc, {}, QStringLiteral("LRCLIB"));
        });
    }

    QNetworkAccessManager network_;
    QPointer<QNetworkReply> reply_;
    quint64 generation_ = 0;
    Track track_;
    QList<Player> sources_;
    std::function<void(LyricsData)> completion_;
};

} // namespace liveaio::tools::lyrics
