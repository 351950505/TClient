# Windows 发布签名与打包

## 当前本地发布：每次打包重新测速

正式发布从后台运行 `release_orchestrator.py run --spec <spec.json> --full-build-dir <同源码树的 OFF 缓存>`。预检后，完整 `full` 和当次镜像测速同时运行；两项都通过，才使用独立的 ON 缓存编译、整理 stage、签名和打包。不额外跑 dry-run、plan 或 affected；日常开发选测不变。正式发布用 MCP 时规格设 `publish: false`，不传 `--publish`；`--publish` 是旧的 CLI 路线，不是 MCP 开关。下文 CI 与 `.55` 的例子是历史说明。

同一候选失败时使用原规格、原工作目录、原 OFF 缓存加 `--resume`。通过的 full 报告及其摘要留在工作目录，与候选和缓存绑定；继续时核对报告原字节、提交和干净工作树，镜像证据按原有新鲜度规则复用。打包先在临时目录生成并验证，成功后才写入正式位置，最后发布本地资产收据。普通打包错误可直接重试；若已有正式输出或进程被强制终止，先核对残留，不覆盖已有文件。

在本地阶段运行时，可按当次授权为已冻结的候选准备 tag 和草稿；草稿不公开。六附件准备好后，将 `phases.package.assets` 一次传给 `start_release_asset_batch`，使用同一个 `release_id` 查 `release_asset_batch_status`。仅在批次完成且正式门禁通过后调用 `publish_release`；发布前仍以 GitHub 六附件摘要校验为准。公开后，并行同步 master 签名清单和验证整包恢复；同一公开资产完整恢复验证通过一次即可结束重复下载。MCP 源码更新后须在下次发布前确认服务已经重载并列出批传工具。

10 分钟预算（参考 v1.7.9.9 的实测片段，不是新流程的联网成绩）：本地阶段 4 分钟左右，已并行的 full 不另占一段；远端上传和公开约 2 分 30 秒；master 同步和整包恢复并行，成功恢复的一次约 1 分 12 秒。把余量留给准备和网络抖动；任何门禁不通过就报告实际停点和用时，不因超时跳过核验。

### 发布构建缓存和阶段计时

- 规格默认复用固定目录 `D:/kehuduan/release-build-cache/tclient-vs2026`；发布规格不要再覆写 `build_dir` 为每版本新目录。它只保存 CMake/VS2026 Release 的增量构建缓存，不保存 stage、assets 或整包。
- 复用前 preflight 校验 CMake source root、VS2026 generator/instance/CMake 路径、Release configuration、Vulkan、`TCLIENT_RELEASE_MIRRORS=ON`、`SERVER=ON`、`TEST_MYSQL=OFF`、`DOWNLOAD_GTEST=ON` 和钉定的 GTest revision。任何一项不匹配都会明确失败；不要手动删改 cache 变量或从另一源码树复制 build 目录。Cache 丢失/不兼容时应核对后换新固定 cache 路径，首次构建需完整下载/生成依赖。
- 命中兼容缓存只跳过未变目标的 CMake 编译工作；仍重新配置、编译受影响目标、运行完整未过滤 testrunner、验证当前提交和版本、probe 绑定镜像、stage/包签名及六附件 SHA。禁止 `--clean-first`，但不得跳过门禁。
- `orchestrator-state.json` 会保留每个 phase 的尝试时间、UTC 起止、耗时、结果与失败类型；console 也会输出 `[done] <phase> Ns`。resume 保留之前的尝试而不会把失败时间覆盖掉。
- ZIP 在创建后通过一趟 `verify_zip_contents` 完成 entry 安全/数量/大小检查、全条目 CRC 解压检查和对照 stage 源文件逐项 SHA；不要再附加第二趟 `testzip()`/整包读写循环。

### 7 分钟发布目标（2026-11-29 实测）

- 本轮 v1.7.9.8 最终一次本地门禁耗时 **434.897 秒（7分15秒）**：镜像探测 74.715 秒、构建 348.375 秒、stage 3.246 秒、package 8.212 秒、preflight 0.263 秒；正式 `full` 另耗时 25.032 秒。构建记录 `build_cache_reused=false`，这是固定缓存首次建立，不是热缓存增量构建的代表值。
- MCP 草稿创建到 Release 公开耗时 **3分17秒**，六个附件已并行上传。按本轮冷缓存数字，单是本地门禁加远端发布约 10分57秒，尚未计 master 清单同步及发布后恢复校验；因此本轮**没有达到 7 分钟**。要达到端到端 7 分钟，热缓存构建需要压到约 1分50秒以内，且网络阶段不能变慢；先测量热缓存真实增量编译，不以假定代替结果。
- 本轮还有一次 0.002 秒的 build 失败，state 只保存 `RuntimeError` 类型、未保存错误消息；随后换了新的 `work_root`，又重复跑了约 75 秒镜像探测。根因没有可用原始消息，不能事后猜测。今后 phase 失败先在**相同 spec 和 work_root** 上用 `--resume`，复用仍新鲜且绑定同一提交的 mirror 证据；只有证据过期/提交改变才重新测速。不要新建第二个 work_root 来恢复。
- 正常发布不额外跑 `--dry-run`：正式 `run` 已先做 preflight；dry-run 留给规格尚未确定的调试。先冻结源代码、测试接线和版本，再对最终候选跑一次正式 `full`；若 full 后任何会进入候选提交的文件改变，按正式门禁重新验证，不在验证前后重复做同一份候选报告。
- 六附件已并行上传；将发布后 full ZIP 下载/恢复校验与 master manifest sync 并行执行，缩短墙钟等待，但分别记录 PASS 后才收尾。保持 `summary.md`/`report.json` 及证据，绝不以 7 分钟目标为由跳过 fresh mirror probe、一次正式 full、testrunner、签名、stage、附件摘要核验或恢复验证。

### v1.7.9.9 真实发布测速（2026-11-29）

- Release `v1.7.9.9` 已真实公开；tag/分支提交 `723a866548b57df1bef5c0c6c9c1dc15f13852df`，master 清单同步提交 `7a87bcdf19bb790edfe65a6b597c55aab3b9ba12`，六附件远端 SHA/size 与本地一致；公开 full ZIP 经恢复核验 1,033/1,033 项。该维护版本不改游戏内功能。
- 从记录的正式全量验证起点 `12:24:13Z` 到 Release 公开 `13:05:14Z` 用时 **41分00.8秒**；从正式 orchestrator preflight `12:43:06Z` 到公开 **22分07.6秒**。本地 `preflight → mirror_probe → build → stage → package` 为 **4分07.6秒**，其中 mirror_probe 183.346s、build 47.716s（`build_cache_reused=true`）、stage 4.152s、package 12.007s。正式 full 最终 PASS 用时 27.961s；所有 BLOCKED/NOT_RUN/FAIL 重试都留在 `D:/kehuduan/release-17909-final-work/run-timing.json`，未计为通过。
- **离 10 分钟差距主要在门外等待**：package ready 到 draft 创建隔了 **11分34秒**；草稿创建到第一个附件上传又隔 **3分58秒**；六附件上传窗口约 2分02秒。下一轮在最终候选 full 通过后即推 tag/branch 并预建草稿，让镜像/构建与草稿准备重叠；package ready 后马上并行上传六附件。此过程仍分别计时，不把等待误算成编译。
- GitHub Release asset 直连首次 HTTP 504；之后直连重试成功但耗时 **1,739.020s（28分59秒）**。同时用本次 fresh mirror 选中的 `ghproxy.icu` **72.238s** 下载同一 full ZIP；两者 SHA-256、CRC 和恢复后 1,033 项逐文件摘要均通过。一次完整恢复通过即满足此项门禁：记录来源与证据，取消本轮启动且仍在重复验证同一资产的下载，不等第二份结果，也不影响独立的 master 清单核验。master-sync MCP 调用也曾超时，但通过读取远端 commit 和两份 raw manifest 文件，确认同步提交及 bytes/hash 一致。
- 计时从接受发布指令开始，分别记录到 Release 公开、到发布后收尾完成的墙钟时间。正式阶段计时另记，不用它代替整轮耗时。v1.7.9.9 的 ZCode 会话记录为到公开 **1小时02分46秒**、到最终回复 **1小时48分03秒**；正式验证起点到公开的 **41分01秒** 不包含前期准备和发布后收尾。
- 发布构建退出后留下 MSBuild `/nodeReuse:true` 空闲节点（其父进程已退出）；确认 PID/命令/创建时间和子进程后清理。后续工具改动已在本地候选加入 `/nr:false` 和测试断言，两个发布脚本测试通过；**该 follow-up 不在 `.9` tag 中，也未推送**。下次发布前应基于此本地工具改动冻结新候选，并按正式门禁验证，避免把本轮 tag 说成含此修复。

TClient 正式发布的 Windows EXE 不做 Authenticode 签名，发布规格使用 `signed_expected: false`。更新清单仍用 Ed25519 签名，更新 ZIP、helper 和六项正式附件照常校验大小及 SHA-256。

发布阶段只接受正式六资产：`DDNet.exe`、`TClient-update-win64.zip`、`TClient-v<版本>-full-win64.zip`、`TClient-update-win64.json`、`TClient-update-win64.json.sig` 和 `TClientUpdater.exe`。已公开的同 tag Release 必须为 `draft=false`、`prerelease=false`，且其 ID 与 `GET /releases/latest` 返回的 ID 相同；检查通过后才继续验证 tag 和远端资产。新建 draft 必须在上传后校验六项远端资产，再发布；发布后还要确认 Release 为 stable 且为 `/releases/latest`，否则不报告成功。`--dry-run` 只运行 preflight，不创建工作目录或状态文件，也不获取发布凭据。

`mirror_probe` 每次从 `https://github.akams.cn/` 获取当次目录，使用客户端的 User-Agent、IPv4、TLS 校验与重定向限制测试当时最新已发布的更新资产。先核对签名清单，再对候选源下载完整更新 ZIP、helper，并验证真实断点续传、大小与 SHA-256；按完整传输表现选出最多 5 个源。没有合格源时停止构建。

测速生成本次 `release-<版本数字>/update-mirrors.json` 和构建目录 `src/generated/tclient_update_mirrors.h`，编排器以 `-DTCLIENT_RELEASE_MIRRORS=ON` 编译进客户端。选中源排在原有备用源与官方直链之前；原有 Ed25519/SHA-256 校验继续生效。新包尚未公开时，以已发布包测速，不依赖待发布资产。

报告绑定本次版本、源码提交和生成头文件哈希；构建、stage、打包与发布前校验 24 小时有效期，并核对实际程序中的镜像及阶段 SHA-256。`--resume` 只接受当前阶段顺序的连续完成记录。旧记录缺测速阶段、证据被修改或过期时，需使用新的发布工作根目录重新测速和构建，不能跳过门禁复用旧包。

仅调试探测器可手动运行（正式包仍走编排器）：

```powershell
python -I "$repo/tclient_scripts/probe_update_mirrors.py" `
  --repo $repo --release-version '<本次版本>' --source-commit '<完整提交哈希>' `
  --output '<本次发布目录>/update-mirrors.json' `
  --header "$vsBuild/src/generated/tclient_update_mirrors.h"
if ($LASTEXITCODE -ne 0) { throw 'Mirror probe failed' }
```

`release.yml` 将 Windows 正式资产的生成放在固定的 `windows-2022` runner，使用 Visual Studio 2022。只有来源核对、干净 stage、Authenticode 签名、Ed25519 清单签名和最终资产验证全部成功，Ubuntu 发布任务才会创建 GitHub Release。

本次修复不代表已经签出正式的 `1.7.8.55` 资产。当前没有可用的正式代码签名证书；提供真实证书并补齐构建产物前，发布应当失败。不要用自签证书、修改信任库或放宽验签要求绕过门槛。

## 发布环境配置

在 GitHub 的 `release` environment 中配置以下 secrets。不要把 PFX、密码或 Ed25519 私钥提交到仓库。

| Secret | 内容 |
| --- | --- |
| `TCLIENT_WINDOWS_PFX_BASE64` | 真实代码签名证书及私钥的 PFX，以 Base64 编码 |
| `TCLIENT_WINDOWS_PFX_PASSWORD` | PFX 的非空密码 |
| `TCLIENT_WINDOWS_CERT_THUMBPRINT` | 上述签名证书的 40 位 SHA-1 指纹，可以带空格；用来选择证书，不是文件摘要算法 |
| `TCLIENT_UPDATE_ED25519_PRIVATE_KEY` | 与客户端内置更新公钥匹配的未加密 Ed25519 PEM |

证书必须具有代码签名用途、有效私钥和受 Windows 信任的证书链。工作流使用 `CurrentUser\My`，显式指定指纹，不自动选择其他证书。PFX 应包含需要的中间证书；签名工具不会安装根证书或修改信任库。

可设置 environment variable `TCLIENT_WINDOWS_TIMESTAMP_URL` 为 HTTPS RFC 3161 时间戳地址，默认 `https://timestamp.digicert.com`。文件签名和时间戳摘要均使用 SHA-256，时间戳失败就停止。

工作流先记录证书存储中的现有指纹，最后在 `finally` 中删除临时 PEM、PFX，以及本次新导入到 `CurrentUser\My` 的证书及私钥。已有证书和无关证书不会被删除。清理失败也会使签名步骤失败。

## 构建产物与来源

运行发布前，需要已存在的 `vA.B.C.D` 标签和成功完成的构建 run ID。工作流要求该 run 是本仓库的 `build.yml` 或 `fast-build.yml` 触发的 `push` 构建，其 `head_sha` 与标签最终指向的提交完全一致；该提交中的 `TCLIENT_APP_VERSION` 也必须与标签一致。发布任务不会替用户创建或移动标签。

同一个构建 run 应有以下 artifact 名称：

- `ddnet-windows-latest`
- `ddnet-ubuntu-22.04`
- `ddnet-macOS-latest`
- `ddnet-android`

Windows artifact 必须只包含一个完整 packaged-build ZIP。ZIP 中只能出现一个 `DDNet.exe`，以它所在目录作为包根。包根必须包含完整运行时 DLL 和以下文件：

- `DDNet.exe`
- `island_media_monitor.exe`
- `netease-watcher.exe`
- `wndhok.dll`
- `steam_api.dll`
- `discord_game_sdk.dll`
- `vulkan-1.dll`

`TClientUpdater.exe` 应与客户端一起提供；如果缺失，工作流只允许从已核对的同一提交在独立 CMake 目录原生构建该 updater，再交给签名步骤。监控程序、watcher 和 hook 必须来自完整且经过审查的构建产物，工作流不会从网络补取。

历史托管构建的 Windows ZIP 可能没有音乐辅助程序。它们不能作为正式 `.55` 发布的完整输入；缺失检查会在导入证书之前给出明确错误。需要先准备包含上述文件的完整构建 artifact，本次修改没有扩展其他构建工作流或添加这些工具的外部源码。

## 签名和打包顺序

1. 在新的临时目录解压构建 ZIP，拒绝绝对路径、路径穿越和符号链接。
2. `prepare_release_stage.py` 从包根读取客户端、updater 和所有根目录 DLL，以显式参数读取三个音乐辅助文件。包根也可作为 `--resources`，但该参数只复制允许的非代码资源；同一提交的 `data/` 覆盖游戏资源。新的 stage 和外置 `stage-inventory.json` 记录来源、角色、大小和 SHA-256。
3. `windows_sign_release.ps1 -Mode Sign` 只签署 `DDNet.exe`、`TClientUpdater.exe` 和 `island_media_monitor.exe`。三个文件都必须有受信任且带有效时间戳的 Authenticode 签名。
4. `steam_api.dll`、`discord_game_sdk.dll`、`vulkan-1.dll` 必须保留有效的厂商签名。所有厂商文件，包括 `netease-watcher.exe`、`wndhok.dll` 和其他 DLL，均保留 inventory 记录的原始字节；不得重新签名或替换。
5. `make_release_assets.py` 必须收到 `--stage-inventory`。它在写 ZIP 前调用 Windows 签名验证，按严格规则生成资产，再使用 `--verify --require-authenticode --stage-inventory ... --full-zip ...` 进行只读验证。完整包、更新包及独立程序必须使用相同的已验签文件。

工作流只把以下六个 Windows 文件交给发布任务，并明确列出上传路径：

- `TClient-windows.zip`
- `TClient-update-win64.zip`
- `TClient-update-win64.json`
- `TClient-update-win64.json.sig`
- `TClientUpdater.exe`
- `DDNet.exe`

`windows-release-audit` 是单独的内部 artifact，保存 provenance inventory 和写入所选 checkout 的 `update/` 原始清单对，保留 30 天。它不作为公开 Release 资产。`signed-windows-release` 保存上述六个最终资产，保留 7 天，供同一次工作流的 Ubuntu 发布任务下载。checkout 中的原始清单不会自动提交或推送到分支。

Actions 清单里的 `TClient-windows.zip` 是该工作流自身的 artifact 名；本地正式包使用上方契约规定的版本化完整包名，不能将该 workflow artifact 直接作为 `phase_publish` 的冻结资产输入。

其他平台继续发布原有 Linux、macOS、Android 包。创建 Release 前先确认所有平台资产存在且非空；Windows 更新清单签名必须是 64 字节原始 Ed25519 签名。

## 本地准备与验证

以下示例需要 Windows、Visual Studio 2022 C++ 工具链、Python 的 `cryptography` 包、Windows SDK SignTool、完整 Release 构建目录，以及已安装的真实代码签名证书。示例路径是占位路径；stage 和报告必须尚不存在，父目录需已存在。

使用 VS2022 的独立构建目录，避免复用其他生成器的 CMake cache。构建客户端和 updater 的示例命令如下；这一步不会生成三个音乐辅助文件，仍需单独提供经过审查的原始文件和完整依赖 DLL。

```powershell
$repo = 'D:/TaterClient-src'
$vsBuild = 'D:/TaterClient-src/build-vs2022-v17855'
cmake -S $repo -B $vsBuild -G 'Visual Studio 17 2022' -A x64 `
  -DDISCORD=ON -DVULKAN=ON -DTOOLS=OFF -DDOWNLOAD_GTEST=OFF -DPREFER_BUNDLED_LIBS=ON
if ($LASTEXITCODE -ne 0) { throw 'VS2022 configuration failed' }
cmake --build $vsBuild --config Release --target game-client TClientUpdater --parallel 2
if ($LASTEXITCODE -ne 0) { throw 'VS2022 build failed' }
```

`--build-dir` 可以直接使用这个新构建的 `Release` 目录；此时将 `--monitor`、`--watcher` 和 `--hook-dll` 分别指向经过审查的文件，不要把它们从历史目录整树混入。下面演示输入已整理为完整 packaged-build 根目录的情况。

```powershell
$repo = 'D:/TaterClient-src'
$build = 'D:/release-input/complete-build'
$stage = 'D:/release-work/fresh-stage'
$report = 'D:/release-work/stage-inventory.json'

python -I "$repo/tclient_scripts/prepare_release_stage.py" `
  --build-dir $build --output $stage --report $report --resources $build `
  --data-dir "$repo/data" `
  --monitor "$build/island_media_monitor.exe" `
  --watcher "$build/netease-watcher.exe" --hook-dll "$build/wndhok.dll"
if ($LASTEXITCODE -ne 0) { throw 'Stage preparation failed' }

powershell.exe -NoProfile -NonInteractive -File "$repo/tclient_scripts/windows_sign_release.ps1" `
  -Directory $stage -Mode Sign -CertificateThumbprint '<真实证书的40位指纹>' `
  -CertificateStoreLocation CurrentUser -TimestampUrl 'https://timestamp.digicert.com'
if ($LASTEXITCODE -ne 0) { throw 'Authenticode signing failed' }

powershell.exe -NoProfile -NonInteractive -File "$repo/tclient_scripts/windows_sign_release.ps1" `
  -Directory $stage -Mode Verify
if ($LASTEXITCODE -ne 0) { throw 'Authenticode verification failed' }
```

完成真实签名后，使用匹配的 Ed25519 私钥调用严格打包器，再执行严格的只读验收。版本必须与实际已核对的源码和标签一致。

```powershell
python -I "$repo/tclient_scripts/make_release_assets.py" `
  --source $stage --stage-inventory $report --version '1.7.8.55' `
  --output 'D:/release-work/assets' --private-key 'D:/release-secrets/update-ed25519.pem' `
  --full-zip 'D:/release-work/assets/TClient-windows.zip' `
  --raw-manifest-dir "$repo/update" --notes-file 'D:/release-work/notes.txt' --quiet
if ($LASTEXITCODE -ne 0) { throw 'Strict packaging failed' }

python -I "$repo/tclient_scripts/make_release_assets.py" `
  --verify --require-authenticode --stage-inventory $report --version '1.7.8.55' `
  --output 'D:/release-work/assets' --full-zip 'D:/release-work/assets/TClient-windows.zip' `
  --raw-manifest-dir "$repo/update"
if ($LASTEXITCODE -ne 0) { throw 'Final asset verification failed' }
```

单独的 `--verify` 继续用于旧版 Ed25519 清单验收，不能作为新版 Windows 正式发布签名验收的替代。没有真实代码签名证书时，可以准备 stage 和 inventory，并确认签名验证拒绝未签名文件；不要将它们标为正式资产或上传。
