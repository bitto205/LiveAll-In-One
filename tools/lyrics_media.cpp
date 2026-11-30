#include <QDateTime>
#include <QProcess>
#include <QStandardPaths>

namespace liveaio::tools::lyrics {

static QString playerName(Player player) {
    switch (player) {
    case Player::QQ: return QStringLiteral("QQ 音乐");
    case Player::NetEase: return QStringLiteral("网易云音乐");
    case Player::Kugou: return QStringLiteral("酷狗音乐");
    default: return QStringLiteral("自动");
    }
}

static QString mediaScript(Player preferred) {
    return QStringLiteral("$preferred = %1\n$ownerPid = %2\n").arg(int(preferred)).arg(QCoreApplication::applicationPid())
        + QString::fromUtf8(R"PS(
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
Add-Type -AssemblyName System.Runtime.WindowsRuntime
$managerType = [Windows.Media.Control.GlobalSystemMediaTransportControlsSessionManager, Windows.Media.Control, ContentType=WindowsRuntime]
$mediaType = [Windows.Media.Control.GlobalSystemMediaTransportControlsSessionMediaProperties, Windows.Media.Control, ContentType=WindowsRuntime]
$asTask = [System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object {
    $_.Name -eq 'AsTask' -and $_.IsGenericMethodDefinition -and $_.GetParameters().Length -eq 1 -and
    $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1'
} | Select-Object -First 1
$managerTask = $asTask.MakeGenericMethod($managerType)
$mediaTask = $asTask.MakeGenericMethod($mediaType)
function Wait-WinRt($method, $operation) {
    $task = $method.Invoke($null, @($operation))
    if (!$task.Wait(2000)) { throw 'Media session request timed out' }
    return $task.Result
}
function Get-PlayerKind($id) {
    switch -Regex ($id) {
        'qqmusic|tencent.*music|QQ音乐' { return 1 }
        'cloudmusic|netease|inflink|网易云' { return 2 }
        'kugou|kgmusic|酷狗' { return 3 }
        default { return 0 }
    }
}
$manager = Wait-WinRt $managerTask ($managerType::RequestAsync())
$owner = [Diagnostics.Process]::GetProcessById($ownerPid)
while (!$owner.HasExited) {
    try {
        $session = $manager.GetCurrentSession()
        if ($preferred -ne 0) {
            if (!$session -or (Get-PlayerKind $session.SourceAppUserModelId) -ne $preferred) {
                $session = $manager.GetSessions() | Where-Object {
                    (Get-PlayerKind $_.SourceAppUserModelId) -eq $preferred
                } | Select-Object -First 1
            }
        }
        $data = @{}
        if ($session) {
            $meta = Wait-WinRt $mediaTask ($session.TryGetMediaPropertiesAsync())
            $timeline = $session.GetTimelineProperties()
            $state = $session.GetPlaybackInfo()
            $id = $session.SourceAppUserModelId
            $kind = Get-PlayerKind $id
            $song = $null
            foreach ($genre in $meta.Genres) {
                if ($genre -match '^NCM-(\d+)$') { $song = $Matches[1]; $kind = 2; break }
            }
            $data = @{
                id = $id; player = $kind; song = $song; title = $meta.Title; artist = $meta.Artist; album = $meta.AlbumTitle
                playing = ($state.PlaybackStatus.ToString() -eq 'Playing')
                position = [long]$timeline.Position.TotalMilliseconds
                duration = [long]($timeline.EndTime - $timeline.StartTime).TotalMilliseconds
                stamp = ([DateTimeOffset]$timeline.LastUpdatedTime).ToUnixTimeMilliseconds()
            }
        }
        [Console]::WriteLine(($data | ConvertTo-Json -Compress))
    } catch {
        [Console]::WriteLine('{}')
    }
    Start-Sleep -Milliseconds 250
}
)PS");
}

class MediaSessionReader final : public QObject {
public:
    explicit MediaSessionReader(QObject* parent) : QObject(parent), process_(this) {
        process_.setProcessChannelMode(QProcess::SeparateChannels);
        QObject::connect(&process_, &QProcess::readyReadStandardOutput, this, [this]() {
            while (process_.canReadLine()) {
                const auto frame = QJsonDocument::fromJson(process_.readLine());
                if (active_ && !restarting_ && frame.isObject() && onFrame) onFrame(frame.object());
            }
        });
        QObject::connect(&process_, &QProcess::readyReadStandardError, this, [this]() { process_.readAllStandardError(); });
        QObject::connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (active_ && error == QProcess::FailedToStart && onFailure) onFailure();
        });
        QObject::connect(&process_, &QProcess::finished, this, [this]() {
            if (!active_) return;
            if (restarting_) { restarting_ = false; launch(); }
            else if (onFailure) onFailure();
        });
    }

    void start(Player player) {
        player_ = player;
        active_ = true;
        if (process_.state() == QProcess::NotRunning) {
            restarting_ = false;
            launch();
        } else {
            restarting_ = true;
            process_.kill();
        }
    }

    void stop() {
        active_ = false;
        restarting_ = false;
        if (process_.state() != QProcess::NotRunning) process_.kill();
    }

    std::function<void(const QJsonObject&)> onFrame;
    std::function<void()> onFailure;

private:
    void launch() {
#ifdef Q_OS_WIN
        const auto root = qEnvironmentVariable("SystemRoot", QStringLiteral("C:/Windows"));
        const QString program = QDir(root).filePath(QStringLiteral("System32/WindowsPowerShell/v1.0/powershell.exe"));
        const auto script = mediaScript(player_);
        const QByteArray utf16(reinterpret_cast<const char*>(script.utf16()), script.size() * 2);
        process_.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
            args->flags |= CREATE_NO_WINDOW;
        });
        process_.start(program, {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"),
                                 QStringLiteral("-EncodedCommand"), QString::fromLatin1(utf16.toBase64())});
#else
        if (onFailure) onFailure();
#endif
    }

    QProcess process_;
    Player player_ = Player::Auto;
    bool active_ = false;
    bool restarting_ = false;
};

} // namespace liveaio::tools::lyrics
