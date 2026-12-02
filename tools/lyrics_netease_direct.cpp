#if defined(Q_OS_WIN) && defined(_WIN64)
#include <tlhelp32.h>
#endif

namespace liveaio::tools::lyrics {

static QJsonArray readNetEaseQueue() {
    const auto local = qEnvironmentVariable("LOCALAPPDATA");
    if (local.isEmpty()) return {};
    QFile queue(QDir(local).filePath(QStringLiteral("Netease/CloudMusic/webdata/file/playingList")));
    constexpr qint64 maxQueueBytes = 4 * 1024 * 1024;
    if (!queue.open(QIODevice::ReadOnly) || queue.size() > maxQueueBytes) return {};
    const auto bytes = queue.read(maxQueueBytes + 1);
    if (bytes.size() > maxQueueBytes) return {};
    return QJsonDocument::fromJson(bytes).object().value("list").toArray();
}

class NetEaseDirectReader final : public QObject {
public:
    explicit NetEaseDirectReader(QObject* parent) : QObject(parent) {
        poll_.setInterval(250);
        QObject::connect(&poll_, &QTimer::timeout, this, [this]() { read(); });
    }

    ~NetEaseDirectReader() override { stop(); }

    void start() {
        poll_.start();
        read();
    }

    void stop() {
        poll_.stop();
        lastFrame_ = {};
#if defined(Q_OS_WIN) && defined(_WIN64)
        detach();
        discovery_.invalidate();
#endif
    }

    std::function<void(const QJsonObject&)> onFrame;

private:
    void publish(QJsonObject frame) {
        if (lastFrame_ == frame) return;
        lastFrame_ = frame;
        frame.insert("direct", true);
        frame.insert("id", "liveaio.netease.direct");
        frame.insert("player", int(Player::NetEase));
        frame.insert("stamp", QDateTime::currentMSecsSinceEpoch());
        if (onFrame) onFrame(frame);
    }

    void read() {
#if defined(Q_OS_WIN) && defined(_WIN64)
        DWORD exitCode = 0;
        if (process_ && (!GetExitCodeProcess(process_, &exitCode) || exitCode != STILL_ACTIVE)) {
            detach();
            discovery_.invalidate();
        }
        if (!process_ && (!discovery_.isValid() || discovery_.hasExpired(1000))) {
            discovery_.start();
            attach();
        }
        if (base_) {
            publish(sample());
            return;
        }
        publish({{"status", status_}});
#else
        publish({{"status", QStringLiteral("网易云直连需要 64 位 Windows 版 LiveAIO")}});
#endif
    }

#if defined(Q_OS_WIN) && defined(_WIN64)
    // Verified against the x64 cloudmusic.dll from NetEase 3.1.44.205670.
    // The PE fingerprint gates the private layout before reading any playback fields.
    static constexpr DWORD moduleTimestamp = 0x6afeccb4;
    static constexpr DWORD moduleSize = 0x2714000;
    static constexpr quintptr playerRva = 0x22032f0;
    static constexpr quintptr positionRva = 0x2196268;

    static DWORD playerPid() {
        const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot == INVALID_HANDLE_VALUE) return 0;
        QHash<DWORD, DWORD> players;
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        for (BOOL found = Process32FirstW(snapshot, &entry); found; found = Process32NextW(snapshot, &entry)) {
            if (lstrcmpiW(entry.szExeFile, L"cloudmusic.exe") == 0)
                players.insert(entry.th32ProcessID, entry.th32ParentProcessID);
        }
        CloseHandle(snapshot);
        for (auto it = players.cbegin(); it != players.cend(); ++it) {
            if (!players.contains(it.value())) return it.key();
        }
        return 0;
    }

    void attach() {
        status_ = QStringLiteral("等待网易云音乐");
        const auto pid = playerPid();
        if (!pid) return;
        status_ = QStringLiteral("网易云直连 · 暂时无法读取播放器");
        process_ = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pid);
        if (!process_) return;
        const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
        if (snapshot != INVALID_HANDLE_VALUE) {
            MODULEENTRY32W module{};
            module.dwSize = sizeof(module);
            for (BOOL found = Module32FirstW(snapshot, &module); found; found = Module32NextW(snapshot, &module)) {
                if (lstrcmpiW(module.szModule, L"cloudmusic.dll") != 0) continue;
                const auto image = reinterpret_cast<quintptr>(module.modBaseAddr);
                IMAGE_DOS_HEADER dos{};
                IMAGE_NT_HEADERS64 pe{};
                if (readValue(image, dos) && dos.e_magic == IMAGE_DOS_SIGNATURE
                    && dos.e_lfanew >= LONG(sizeof(dos)) && dos.e_lfanew <= 4096
                    && readValue(image + dos.e_lfanew, pe)) {
                    if (module.modBaseSize == moduleSize && pe.Signature == IMAGE_NT_SIGNATURE
                        && pe.FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64
                        && pe.FileHeader.TimeDateStamp == moduleTimestamp
                        && pe.OptionalHeader.SizeOfImage == moduleSize) {
                        base_ = image;
                    } else {
                        status_ = QStringLiteral("网易云直连 · 当前客户端版本暂未适配");
                    }
                    CloseHandle(snapshot);
                    return;
                }
                break;
            }
            CloseHandle(snapshot);
        }
        detach();
    }

    void detach() {
        if (process_) CloseHandle(process_);
        process_ = nullptr;
        base_ = 0;
        songId_.clear();
        song_ = {};
        queueRetry_.invalidate();
    }

    bool readBytes(quintptr address, void* data, SIZE_T size) const {
        SIZE_T read = 0;
        return ReadProcessMemory(process_, reinterpret_cast<LPCVOID>(address), data, size, &read)
            && read == size;
    }

    template <typename T>
    bool readValue(quintptr address, T& value) const {
        return readBytes(address, &value, sizeof(value));
    }

    QString readSongId(quintptr audio) const {
        quintptr info = 0;
        quint64 length = 0;
        if (!readValue(audio + 0x50, info) || !info) return {};
        auto characters = info + 0x10; // MSVC string within the active track.
        char bytes[32];
        if (!readValue(characters + 0x10, length) || !length || length > sizeof(bytes)
            || (length > 15 && (!readValue(characters, characters) || !characters))
            || !readBytes(characters, bytes, length)) return {};
        const QByteArray key(bytes, qsizetype(length));
        const auto separator = key.indexOf('_');
        if (separator <= 0) return {};
        const auto id = key.first(separator);
        for (const auto c : id) {
            if (c < '0' || c > '9') return {};
        }
        return QString::fromLatin1(id);
    }

    QJsonObject sample() {
        const auto audio = base_ + playerRva;
        int state = 0;
        double duration = 0;
        double position = 0;
        if (!readValue(audio + 0x60, state) || (state != 1 && state != 2))
            return {{"status", QStringLiteral("网易云直连 · 等待歌曲")}};
        const auto id = readSongId(audio);
        if (id.isEmpty() || !readValue(audio + 0xa8, duration) || !readValue(base_ + positionRva, position)
            || id != readSongId(audio) || !std::isfinite(duration) || !std::isfinite(position)
            || duration <= 0 || duration > 86400 || position < 0 || position > duration + 1) {
            return {{"status", QStringLiteral("网易云直连 · 等待有效播放进度")}};
        }
        if (songId_ != id || (song_.isEmpty() && queueRetry_.hasExpired(1000))) {
            songId_ = id;
            song_ = {};
            queueRetry_.start();
            for (const auto& entry : readNetEaseQueue()) {
                const auto row = entry.toObject();
                const auto track = row.value("track").toObject();
                if (fieldId(row.value("id")) != id && fieldId(track.value("id")) != id) continue;
                song_ = track;
                break;
            }
        }
        const auto title = song_.value("name").toString();
        if (title.isEmpty()) return {{"status", QStringLiteral("网易云直连 · 等待播放队列更新")}};
        return {{"title", title}, {"artist", artistNames(song_.value("artists").toArray())},
                {"album", song_.value("album").toObject().value("name")}, {"song", id},
                {"duration", qRound64(duration * 1000)}, {"position", qRound64(qMin(position, duration) * 1000)},
                {"playing", state == 1}, {"paused", state == 2}};
    }

    HANDLE process_ = nullptr;
    quintptr base_ = 0;
    QString status_;
    QString songId_;
    QJsonObject song_;
    QElapsedTimer discovery_;
    QElapsedTimer queueRetry_;
#endif

    QTimer poll_;
    QJsonObject lastFrame_;
};

} // namespace liveaio::tools::lyrics

