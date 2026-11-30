# listener — 平面纯 Go

| 文件 | 内容 |
|------|------|
| `listener.go` | Manager / 路由注册 / 帧解析 `TryParseFrame` |
| `browser.go` | 浏览器公用、线路 1/2、进房检查、登录 |
| `route3.go` | 线路 3（proxy_shell；系统代理读写在 companion） |
| `route4.go` | 线路 4 PrepareR4 + Shell IPC |
| `companion.go` | 伴侣 patch、系统代理、hideCmd（Windows） |
| `livepb/` | protobuf |
| `proxy_shell*` | MITM 二进制与源码 |

## 线路四安装与生命周期

- 安装器与卸载器共用 `scripts/installer_preflight.ps1`：先请求伴侣正常关窗并等待进程退出，再通过 Core 的 `shutdown` 握手断连收尾，等待 LiveAIO 和代理释放。未完成就中止，不使用 `taskkill /F /T`。
- 伴侣关闭到托盘时不会强杀；需手动完全退出后重试。脚本按安装目录匹配进程，不按同名进程全局终止。
- Patch / Unpatch 在连接中或伴侣进程仍运行时拒绝执行；写文件采用同目录临时文件完整替换，catalog 写入失败会恢复原 index.js。
- 已部署代理与当前包不一致时，界面显示“更新 Patch”；重新 Patch 会更新 exe，而非直接返回已完成。
- `proxy_shell --init-ca` 仅初始化证书，正常退出，不占代理端口；取消旧的“两秒后强杀”初始化方式。
- proxy_shell 启动先占有代理和 IPC 两个本地端口，任一冲突则释放已占端口并退出。CA 异常降级为隧道；IPC 停止接收时写入超时后分离，避免持续卡住伴侣转发。

离线回归：`go test ./listener -skip 'TestManagerReconnectTwice|TestReconnectCaptureTwice'`、`go test ./core`；在 `listener/proxy_shell_go` 下运行 `go test -race ./...`。安装器假进程测试：`powershell -NoProfile -File scripts/installer_preflight_test.ps1`。真实开播时升级、关闭到托盘及崩溃恢复仍需使用测试账号人工回归。
