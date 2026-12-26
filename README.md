<div align="center">

<img src="https://github.com/Audrey-cn.png?size=96" width="72" height="72" style="border-radius: 50%;" alt="Audrey-cn" />

# SRW OG: The Moon Dwellers — Android ARM64 AOT Port

[简体中文](#zh-cn) · [日本語](#ja) · [한국어](#ko) · [English](#en)

**PS4 x86-64 → Android ARM64 Ahead-of-Time Static Recompilation · System Vulkan / Turnip · Direct Touch**

[![Platform](https://img.shields.io/badge/Platform-Android%20ARM64%20(API%2026%2B)-3DDC84?style=flat-square&logo=android&logoColor=white)](https://developer.android.com/)
[![Graphics](https://img.shields.io/badge/Renderer-Vulkan%20%2B%20Turnip%201.4.370-AC162C?style=flat-square&logo=vulkan&logoColor=white)](https://www.vulkan.org/)
[![Release](https://img.shields.io/badge/Android-1.5.0%20Launcher-0A66C2?style=flat-square)](#launcher-150)
[![APK](https://img.shields.io/badge/APK-Separate%20game%20data-6F42C1?style=flat-square)](#build-a-local-byog-copy)
[![BYOG](https://img.shields.io/badge/Assets-BYOG%20Only%20(Zero%20Copyrighted%20Data)-D97706?style=flat-square)](#legal--non-commercial-study-disclaimer)
[![License](https://img.shields.io/badge/License-GPL--2.0-blue?style=flat-square)](LICENSE)

<br />

<img src="docs/showcase/00_hero_lunar_battle.webp" alt="SRW OG: The Moon Dwellers running natively on Android ARM64 Vulkan" width="96%" />

*Real Android hardware capture (`Snapdragon 7+ Gen 2`, Turnip Vulkan 1.4.370, 5-tap CAS clarity, zero virtual gamepad clutter).*

</div>

---

<a id="launcher-150"></a>

## 1.5.0 · 画质与存档 / 画質とセーブ / 화질 및 저장 데이터 / Graphics and saves

[简体中文](#zh-cn) · [日本語](#ja) · [한국어](#ko) · [English](#en) · [Update protocol](docs/android-launcher-updates.md)

**1.5.0 APK** · 直接覆盖安装，保留数据 · データを消さずに上書きインストール · 기존 앱을 삭제하지 않고 덮어 설치 · Install over the existing app with the same signing key.

<details>
<summary>1.4.0 / 1.3.0 · 历史版本 / 以前のバージョン / 이전 버전 / Previous releases</summary>

<a id="launcher-140"></a>

## 1.4.0 · 热更新 / ホットアップデート / 핫 업데이트 / Native updates

[Update protocol](docs/android-launcher-updates.md)

| | |
|---|---|
| 简体中文 | 旧版请先覆盖安装 1.4.0，勿卸载或清除数据。长按图标 → 更新与反馈 → 检查更新。以后兼容的运行库和 Turnip 驱动可在确认下载后于下次启动生效，试用启动失败自动回退。启动器本身仍需安装新 APK。新增横屏双向旋转、普通缓冲区兼容与启动诊断。 |
| 日本語 | 旧版に 1.4.0 を上書きし、アプリのデータを残してください。アイコンの長押しで更新画面を開けます。対応するランタイムと Turnip はダウンロードを承認すると次の起動で有効になり、起動失敗時に元に戻ります。ランチャーの更新には APK が必要です。左右の横画面、通常バッファ、起動診断に対応しました。 |
| 한국어 | 기존 앱을 지우지 말고 1.4.0을 덮어 설치하세요. 아이콘을 길게 눌러 업데이트 화면을 엽니다. 호환 런타임과 Turnip은 다운로드 승인 후 다음 실행 시 적용되며 시작에 실패하면 이전 버전으로 돌아갑니다. 런처 변경에는 APK 설치가 필요합니다. 양방향 가로 화면, 일반 버퍼와 시작 진단을 지원합니다. |
| English | Install 1.4.0 over the existing app without clearing storage. Long-press the icon to check for updates. Approved runtime and Turnip snapshots take effect on the next launch and roll back on a detected startup failure. Launcher changes still require an APK. This release also adds both landscape orientations, dense buffers and improved startup diagnostics. |

<a id="launcher-130"></a>

## 1.3.0 · 更新与反馈 / 更新とフィードバック / 업데이트 및 피드백 / Updates and feedback

| | |
|---|---|
| 简体中文 | 1.2.0 用户请用同签名新版 APK 覆盖安装，勿卸载或清除数据。长按图标选「更新与反馈」，也可从导入页或图形恢复页进入。签名配置可调整双击和机型策略，启动失败时回退。原生更新须确认安装。反馈可预览、复制、分享或在 GitHub 确认公开提交。 |
| 日本語 | 1.2.0 からは同じ署名の APK で上書きし、データを消去しないでください。アイコンの長押し、データ取込画面、または復旧画面から更新と報告を開けます。署名済みのタップ設定や機種別設定は起動失敗時に元に戻ります。APK の更新には確認が必要です。報告は編集、コピー、共有でき、GitHub への投稿は公開されます。 |
| 한국어 | 1.2.0에서는 기존 앱을 삭제하지 말고 같은 서명의 새 APK를 덮어 설치하세요. 아이콘을 길게 누르거나 데이터 가져오기 및 복구 화면에서 업데이트와 피드백을 열 수 있습니다. 시작 실패 시 서명된 터치 및 기기 설정이 이전 상태로 돌아갑니다. APK 설치에는 확인이 필요합니다. 보고서를 편집, 복사, 공유하거나 GitHub에 공개 등록할 수 있습니다. |
| English | Upgrade 1.2.0 in place with the same signing key. Keep app storage intact. Long-press the icon or open the import or recovery screen. Signed touch and device settings roll back on a detected startup crash. APK updates require confirmation. Preview, copy, share or explicitly submit a public issue on GitHub. |

[Launcher details and offline signing](docs/android-launcher-updates.md) · [Public issues](https://github.com/Audrey-cn/srwog-md-android/issues)

</details>

<a id="android-graphics-recovery"></a>
<a id="graphics-111"></a>

## 1.1.1 · 图形与启动 / グラフィックスと起動 / 그래픽 및 시작 / Graphics & startup

[简体中文](#zh-cn) · [日本語](#ja) · [한국어](#ko) · [English](#en)

<img src="docs/showcase/05_graphics_recovery.png" width="760" alt="Graphics recovery on a Lenovo Y700 showing Turnip, system Vulkan, compatibility mode, cache cleanup and report sharing" />

**Lenovo Y700 · Adreno 840 · Android 16** — System Vulkan 1.4.295 and Turnip 1.4.370 both reached the title sequence at 1080p. The recovery screen lists only the driver options available on the device.

---

## Real-Device Showcase (`Android ARM64 · M6.1`)

| Pilot Cut-In (`60 FPS · Hardware HEVC`) | Lunar Tactical Grid (`AOT Direct Touch`) |
| :---: | :---: |
| <img src="docs/showcase/01_cutin_720p_hevc.webp" alt="Pilot cut-in running smoothly on Android ARM64" width="100%" /> | <img src="docs/showcase/02_tactical_map_clean.webp" alt="Clean lunar tactical map with zero D-pad clutter" width="100%" /> |
| **Original M6.1 Command Wheel (Tactical Map)** | **Unified Intermission Rotary & Smart Scale** |
| <img src="docs/showcase/03_rotary_wheel_map.webp" alt="7-wing cold-blue steel rotary wheel on tactical map" width="100%" /> | <img src="docs/showcase/04_intermission_unified_rotary.webp" alt="Unified rotary wheel in intermission menu" width="100%" /> |

---

<a id="zh-cn"></a>

## 简体中文 · 新功能与操作

适用于支持 Vulkan 的 Android 8.0 及以上 ARM64 设备。请自备合法持有的游戏数据。APK 与数据包分开存放，[构建与数据目录](#build-a-local-byog-copy)见下文。四语说明不改变游戏内语言。

### 1.5.0 · 从哪里打开新功能

先保存并退出游戏，长按桌面图标，选择 **画质与存档**。如果桌面不支持快捷方式，也可以从数据导入页或图形恢复页进入画质和存档管理。

- **画质与帧率**　可选自动、性能（720p）、均衡（900p）或高清（1080p）。可单独调整纹理过滤、锐化、着色器预热和异步呈现。打开帧率显示后点「保存设置」，下次启动生效。骁龙 870 可先试性能档。当前运行库支持显示 FPS，暂不支持手动限帧。
- **存档管理**　导出单个存档或全部存档，导入本安卓版的 ZIP 时可预览冲突、确认覆盖并恢复上一次备份。卸载前请把 ZIP 保存到应用目录之外。
- **游戏数据位置**　可在默认目录与 `Android/media` 间切换。两处共用存档，游戏资源不会自动迁移。新目录为空时需重新导入 `GameData.zip`。
- **地图操作**　直接触控模式下，双指张开放大、捏合缩小，双指轻点仍为 ×。
- **下载运行环境**　1.5.0 已内置第 6 版运行库，包含骁龙 870 启动时的内存对齐修复。仅配置了更新渠道的版本会显示下载入口，可长按图标或在恢复页检查。服务器支持时可断点续传。

### 1.1.1 · 启动闪退怎么办

首次启动会检查系统 Vulkan 的功能和显示格式。支持的 Adreno 设备优先使用内置 Turnip，其他 GPU 使用符合要求的系统驱动。**玄戒 O3 尚未实机验证。**

1. **首次闪退**后再次打开游戏。检测到启动崩溃时，程序会尝试兼容模式，有可用的备用驱动时会切换驱动。连续两次启动失败会打开恢复页。
2. **手动打开**时先退出游戏，在支持快捷方式的桌面长按图标，选择「图形与启动」。可选「自动修复并启动」或「兼容模式启动」。兼容模式隔离缓存，跳过着色器预热并关闭异步呈现。
3. **恢复常规模式**时选择「使用 Turnip」或「使用系统 Vulkan」。启动稳定显示 300 帧后会记住成功的配置。「清理着色器缓存」保留存档，下次启动可能较慢。
4. **反馈问题**时点「导出诊断报告」，再点底部提示分享 `graphics-report.txt`。报告包含设备、驱动、最近启动阶段和异常退出信息，不含存档或原始系统日志。

### 操作指南

| 操作 | 用法 |
|---|---|
| 标准手柄 | 使用 Android 原生手柄模式。按实体位置映射，下 A＝×、右 B＝○、左 X＝□、上 Y＝△。Start 对应 OPTIONS，Select 对应触摸板按下。支持十字键、双摇杆、L1/R1、模拟 L2/R2 和 L3/R3。触屏可随时接管。 |
| 虚拟按键 | 默认关闭。打开右侧轮盘，向上滑到第 9 项「虛擬按鍵」。开启后在轮盘下方调整透明度，收起轮盘即可使用固定布局的双摇杆和按键。支持同时按键。游戏画面的点击、双击、长按和拖动手势暂停，关闭后恢复。 |
| 双击确认 | 在游戏画面同一位置快速轻点两次，直接按一次 ○，无需对准光标。第一下若已确认，第二下不会再确认。要改选其他行，请先单击，等高亮移到该行再点。 |
| 地图与摇杆 | 单击以手指按下的位置为准。点当前光标或其边缘相当于按 ○，点其他机体或地格会先移动光标，到位后确认。按住画面任意位置设定隐形左摇杆中心，拖动控制方向，回到中心或松手停止。拖动后松手不会确认。 |
| 菜单与武器 | 地图指令、整备主菜单、战斗行动和武器列表支持整行点击。点其他行只移动高亮，点高亮行相当于按 ○。辅助机体与反击的行动菜单都能直接点选「变更武器」。灰色项目可查看，能否使用由游戏判定。 |
| 轮盘与整备 | 从画面右侧向内滑动，触发区已向内扩展。上下滑动轮盘可找到「整備操作」，用于切换机体、加减、返回和确认。「跳過演出」向游戏发送 R1＋OPTIONS，支持跳过的剧情才会响应。 |
| 战斗速度 | 冷启动默认 **1× 常速**，高刷屏按游戏请求的同步间隔限制出帧。轮盘依次切换常速、智能变速、手动 2×。智能模式识别到战斗时会切到 2×。点顶部速度标记即可恢复常速。战斗演出或剧情对话中，单指在画面上按住半秒可持续按下 R1＋○ 快进，松手停止。双指轻点相当于按 ×。 |
| 过关存档 | **SAVE** 可新建存档或选择已有记录，覆盖前需要再次确认。**LOAD** 按保存时间从新到旧列出关卡。点一行选中，再点高亮行或底部按钮确认。手柄用方向键或左摇杆选择，○ 确认，× 返回。 |
| 存档与后台 | 点地图空格打开指令，选择中途保存，确认前留意是否会覆盖旧记录。标题画面选 **CONTINUE** 恢复。按 Home 或在轮盘关闭时连按两次返回可切到后台。系统回收进程后需重新读档。 |
| 显示 | 轮盘可切换原生 16:9、全屏和智能缩放，启动时沿用上次的画面比例。Android 控件以屏幕分辨率绘制。Adreno 840 使用 Turnip 时场景默认 1080p，可[调整内部分辨率](#resolution)。 |

<a id="ja"></a>

## 日本語 · 新機能と操作方法

Vulkan 対応の Android 8.0 以上の ARM64 端末が対象です。ご自身で正規に入手したゲームデータを APK とは別に用意してください。[ビルドとデータの配置](#build-a-local-byog-copy)を参照してください。このガイドの言語を選んでもゲーム内の言語は変わりません。

### 1.5.0 · 新機能の使い方

セーブしてゲームを終了し、ホーム画面でアイコンを長押しして **画质与存档** を選びます。ショートカットが使えない場合は、データの取り込み画面や復旧画面からも画質設定とセーブ管理を開けます。

- **画质与帧率**　自動、軽量（720p）、標準（900p）、高画質（1080p）から選びます。異方性フィルタリング、シャープネス、シェーダーの事前準備、非同期表示、FPS 表示を個別に変更できます。「保存设置」で保存すると次回起動時に反映されます。現行版ではフレームレートの上限は指定できません。
- **存档管理**　個別または全スロットを ZIP に書き出せます。この Android 版の ZIP を読み込む際は上書き対象を確認でき、直前のバックアップに戻せます。アンインストール前に ZIP をアプリの外に保存してください。
- **游戏数据位置**　標準の場所と `Android/media` でセーブを共有します。ゲームデータは自動で移動しません。空の場所に切り替えたら `GameData.zip` を再度読み込んでください。
- **マップ操作**　直接タッチ操作では指 2 本を開くと拡大、閉じると縮小、タップすると × です。
- **下载运行环境**　同梱のランタイム第 6 版には Snapdragon 870 の起動時のメモリアラインメント修正が含まれます。更新先が設定されたビルドでは、アイコンの長押しや復旧画面から更新を確認できます。対応サーバーでは中断したダウンロードを再開できます。

### 1.1.1 · 起動時に終了する場合

起動時にシステムの Vulkan 機能と表示形式を確認します。対応する Adreno では内蔵の Turnip を優先し、その他の GPU では要件を満たすシステムドライバーを使います。**Xring O3 での実機確認はまだ行っていません。**

1. **起動直後に終了したら**もう一度開いてください。クラッシュが検出されると互換モードで再試行し、利用できる別のドライバーがあれば切り替えます。起動に 2 回続けて失敗すると復旧画面が開きます。
2. **手動で開くには**ゲームを終了し、ショートカット対応のホーム画面でアイコンを長押しして「图形与启动」を選びます。「自动修复并启动」で自動復旧、「兼容模式启动」で互換モードを選べます。互換モードではキャッシュを分け、シェーダーの事前準備と非同期表示を無効にします。
3. **通常モードに戻すには**「使用 Turnip」または「使用系统 Vulkan」を選びます。300 フレームの安定表示後に設定が保存されます。「清理着色器缓存」はセーブデータを残しますが、次の起動に時間がかかることがあります。
4. **不具合を報告するには**「导出诊断报告」を選び、下部のメッセージをタップして `graphics-report.txt` を共有します。端末、ドライバー、起動段階、異常終了の情報が含まれます。セーブデータやシステムログの原文は含まれません。

### 操作ガイド

| 項目 | 操作方法 |
|---|---|
| ゲームパッド | Android 標準のゲームパッドモードを使います。下の A は ×、右の B は ○、左の X は □、上の Y は △ です。Start は OPTIONS、Select はタッチパッドの押し込みに対応します。方向キー、左右スティック、L1/R1、アナログ L2/R2、L3/R3 が使えます。画面に触れるとタッチ操作に戻ります。 |
| バーチャルパッド | 初期設定はオフです。右のホイールを上にスワイプし、9 番目の「虛擬按鍵」をオンにします。ホイールの下で透明度を調整し、閉じると固定配置の左右スティックとボタンで操作できます。同時押しに対応します。オフにすると画面タップ、ダブルタップ、長押し、ドラッグ操作に戻ります。 |
| ダブルタップで決定 | ゲーム画面の同じ場所を素早く2回タップすると、カーソルの位置にかかわらず ○ を1回押せます。最初のタップで決定した場合、2回目は無効です。別の行を選ぶには、1回タップしてハイライトが移ってから、もう一度タップします。 |
| マップとスティック | タップは最初に指が触れた位置で判定します。カーソルの中央や縁をタップすると ○ で決定します。別の機体やマスでは、カーソルが移動してから決定します。画面に触れた位置が見えない左スティックの中心です。ドラッグで移動し、中心に戻すか指を離すと止まります。ドラッグ後に指を離しても決定されません。 |
| メニューと武器 | マップコマンド、インターミッションのメインメニュー、戦闘時の行動選択、武器一覧では行のどこでもタップできます。別の行をタップすると選択が移り、選択中の行をタップすると ○ で決定します。援護機と反撃の行動メニューでは「武器変更」を直接タップできます。グレーの武器も詳細を確認できますが、使用条件はゲームに従います。 |
| コマンドホイール | 画面右側から内側へスワイプします。端から少し離れた場所でも開けます。ホイールを上下に動かして「整備操作」を開くと、機体切替、増減、戻る、決定が使えます。「跳過演出」は R1＋OPTIONS を送り、スキップ可能なイベントを進めます。 |
| 戦闘速度 | 起動時は **1× 等速** です。高リフレッシュレートの端末でもゲームが指定した同期間隔を守ります。ホイールで等速、自動、手動 2× の順に切り替えます。自動では戦闘を検出すると 2× になります。画面上部の速度表示をタップすると等速に戻ります。戦闘演出や会話中に画面を指1本で0.5秒長押しすると、R1＋○ で早送りします。指を離すと止まります。指2本でタップすると × を押せます。 |
| クリア後のセーブ | **SAVE** では新規作成か既存のデータを選びます。上書きには確認が必要です。**LOAD** では新しい順に表示されます。行を選び、同じ行か下のボタンをタップして決定します。ゲームパッドでは方向キーか左スティックで選択し、○ で決定、× で戻ります。 |
| セーブと再開 | マップの空きマスをタップして中断セーブを選び、上書きの有無を確認します。タイトルの **CONTINUE** で再開します。ホームに戻るか、ホイールを閉じて戻るを 2 回押すとバックグラウンドに移ります。OS がプロセスを終了した場合はロードが必要です。 |
| 表示 | 16:9、全画面、スマート表示から選べます。前回の設定は起動時から反映されます。Android の操作パネルは端末の解像度で描画します。Adreno 840 と Turnip の組み合わせでは[内部解像度](#resolution)の初期値は 1080p です。 |

<a id="ko"></a>

## 한국어 · 새 기능과 조작법

Vulkan을 지원하는 Android 8.0 이상 ARM64 기기가 필요합니다. 정식으로 소유한 게임 데이터를 APK와 별도로 준비하세요. [빌드 및 데이터 배치](#build-a-local-byog-copy)를 참고하세요. 안내서의 언어를 바꿔도 게임 내 언어는 바뀌지 않습니다.

### 1.5.0 · 새 기능 사용법

저장 후 게임을 종료하고 홈 화면에서 아이콘을 길게 눌러 **画质与存档** 을 선택하세요. 바로가기를 지원하지 않는 기기에서는 데이터 가져오기 화면이나 복구 화면에서도 화질 설정과 저장 데이터 관리를 열 수 있습니다.

- **画质与帧率**　자동, 성능(720p), 균형(900p), 고화질(1080p) 중에서 선택하세요. 이방성 필터링, 선명도, 셰이더 사전 준비, 비동기 화면 표시와 FPS 표시를 조절할 수 있습니다. ‘保存设置’를 누르면 다음 실행부터 적용됩니다. 현재 런타임은 프레임 제한을 지원하지 않습니다.
- **存档管理**　슬롯 하나 또는 전체를 ZIP으로 내보낼 수 있습니다. 이 Android 버전의 ZIP을 가져올 때 덮어쓸 항목을 확인하고 이전 백업으로 복원할 수 있습니다. 앱을 삭제하기 전에 ZIP을 앱 폴더 밖에 보관하세요.
- **游戏数据位置**　기본 경로와 `Android/media`는 저장 데이터를 공유합니다. 게임 파일은 자동으로 이동하지 않습니다. 빈 경로로 바꾸면 `GameData.zip`을 다시 가져오세요.
- **지도 조작**　직접 터치 모드에서 두 손가락을 벌리면 확대하고 오므리면 축소합니다. 두 손가락으로 가볍게 누르면 ×가 입력됩니다.
- **下载运行环境**　내장 런타임 6판에는 Snapdragon 870의 시작 시 메모리 정렬 문제 수정이 포함됩니다. 업데이트 채널이 설정된 빌드에서는 아이콘을 길게 누르거나 복구 화면에서 업데이트를 확인하세요. 서버가 지원하면 이어받을 수 있습니다.

### 1.1.1 · 시작 중 게임이 종료될 때

게임을 시작할 때 시스템 Vulkan 기능과 화면 형식을 확인합니다. 지원되는 Adreno 기기에서는 내장 Turnip을 우선 사용하며, 다른 GPU에서는 요구 사항을 충족하는 시스템 드라이버를 사용합니다. **Xring O3 실기기에서는 아직 확인하지 않았습니다.**

1. **시작 중 종료되면** 게임을 다시 여세요. 충돌이 감지되면 호환 모드로 다시 시도하며, 사용 가능한 다른 드라이버가 있으면 전환합니다. 두 번 연속 시작에 실패하면 복구 화면이 열립니다.
2. **직접 열려면** 게임을 종료하고 바로가기를 지원하는 홈 화면에서 아이콘을 길게 누른 뒤 「图形与启动」을 선택하세요. 「自动修复并启动」은 자동 복구, 「兼容模式启动」은 호환 모드입니다. 호환 모드에서는 캐시를 분리하고 셰이더 사전 준비와 비동기 화면 표시를 끕니다.
3. **일반 모드로 돌아가려면** 「使用 Turnip」 또는 「使用系统 Vulkan」을 선택하세요. 300프레임이 안정적으로 표시되면 설정을 기억합니다. 「清理着色器缓存」을 눌러도 저장 데이터는 유지되며, 다음 시작은 느릴 수 있습니다.
4. **문제를 제보하려면** 「导出诊断报告」를 누르고 하단 안내를 눌러 `graphics-report.txt`를 공유하세요. 기기, 드라이버, 마지막 시작 단계와 비정상 종료 정보가 포함됩니다. 저장 데이터와 원본 시스템 로그는 포함되지 않습니다.

### 조작 가이드

| 항목 | 조작법 |
|---|---|
| 게임패드 | Android 표준 게임패드 모드를 사용하세요. 아래 A는 ×, 오른쪽 B는 ○, 왼쪽 X는 □, 위 Y는 △입니다. Start는 OPTIONS, Select는 터치패드 클릭에 해당합니다. 방향키, 양쪽 스틱, L1/R1, 아날로그 L2/R2, L3/R3을 지원합니다. 화면을 터치하면 터치 조작으로 돌아갑니다. |
| 가상 패드 | 기본값은 꺼짐입니다. 오른쪽 휠을 위로 밀어 9번째 항목인 ‘虛擬按鍵’을 켜세요. 휠 아래에서 투명도를 조절하고 휠을 닫으면 고정된 두 스틱과 버튼을 사용할 수 있습니다. 여러 버튼을 동시에 누를 수 있습니다. 끄면 게임 화면 탭, 두 번 탭, 길게 누르기, 드래그가 다시 작동합니다. |
| 두 번 탭해 확정 | 게임 화면의 같은 곳을 빠르게 두 번 탭하면 커서 위치와 관계없이 ○ 버튼을 한 번 누릅니다. 첫 탭으로 이미 확정했다면 두 번째 탭은 무시됩니다. 다른 행을 선택하려면 한 번 탭하고 강조 표시가 옮겨간 뒤 다시 탭하세요. |
| 지도와 스틱 | 처음 손가락이 닿은 위치를 기준으로 탭을 인식합니다. 커서의 가운데나 가장자리를 탭하면 ○ 버튼을 누른 것처럼 선택이 확정됩니다. 다른 기체나 칸을 탭하면 커서가 이동한 뒤 선택이 확정됩니다. 화면에 처음 손가락을 댄 곳이 보이지 않는 왼쪽 스틱의 중심입니다. 드래그하면 이동하고, 중심으로 돌아오거나 손을 떼면 멈춥니다. 드래그 후 손을 떼도 선택이 확정되지 않습니다. |
| 메뉴와 무기 | 맵 명령, 인터미션 메인 메뉴, 전투 행동 선택, 무기 목록에서는 행 전체를 탭할 수 있습니다. 다른 행을 탭하면 강조 표시만 이동하고, 강조된 행을 탭하면 ○ 버튼처럼 선택이 확정됩니다. 지원 기체와 반격 행동 메뉴에서 무기 변경을 직접 탭할 수 있습니다. 회색 항목도 살펴볼 수 있으며 사용 가능 여부는 게임에서 결정합니다. |
| 커맨드 휠 | 화면 오른쪽에서 안쪽으로 스와이프하세요. 가장자리에서 조금 떨어진 곳에서도 열립니다. 휠을 위아래로 밀어 ‘整備操作’를 열면 기체 전환, 수치 조절, 뒤로 가기, 확인 버튼이 나타납니다. ‘跳過演出’은 R1＋OPTIONS를 입력해 건너뛸 수 있는 이벤트를 넘깁니다. |
| 전투 속도 | 앱을 새로 실행하면 **1× 기본 속도**로 시작합니다. 고주사율 화면에서도 게임이 요청한 동기화 간격을 따릅니다. 휠에서 기본, 자동, 수동 2× 순으로 전환합니다. 자동 모드에서는 전투가 감지되면 2×로 바뀝니다. 상단 속도 표시를 탭하면 기본 속도로 돌아갑니다. 전투 연출이나 대화 중 한 손가락으로 화면을 0.5초간 길게 누르면 R1＋○로 빨리 감습니다. 손을 떼면 멈춥니다. 두 손가락으로 탭하면 × 버튼이 입력됩니다. |
| 스테이지 클리어 후 저장 | **SAVE**에서 새로 저장하거나 기존 기록을 선택할 수 있습니다. 덮어쓰기 전에 한 번 더 확인합니다. **LOAD**는 최신 저장 순으로 표시됩니다. 행을 선택한 뒤 같은 행이나 아래 버튼을 탭하세요. 게임패드는 방향키나 왼쪽 스틱으로 선택하고 ○로 확인, ×로 돌아갑니다. |
| 저장과 복귀 | 지도에서 빈칸을 탭하고 중간 저장을 선택하세요. 기존 저장을 덮어쓰는지 확인한 뒤 진행하세요. 타이틀의 **CONTINUE**로 이어 할 수 있습니다. 홈을 누르거나 휠을 닫고 뒤로 가기를 두 번 누르면 앱이 백그라운드로 이동합니다. 시스템이 프로세스를 종료하면 저장 데이터를 불러와야 합니다. |
| 화면 | 원본 16:9, 전체 화면, 스마트 모드 중 마지막으로 선택한 설정이 시작부터 적용됩니다. Android 조작 버튼은 기기 해상도로 표시됩니다. Adreno 840에서 Turnip을 쓰면 기본 [내부 해상도](#resolution)는 1080p입니다. |

<a id="en"></a>

## English · New features and controls

Use a Vulkan-capable ARM64 device running Android 8.0 or later. Supply your own legally obtained game data separately from the APK. See [local builds and data layout](#build-a-local-byog-copy). These translations cover the guide only. The game keeps its original language.

### 1.5.0 · Getting started

Save and exit the game. Long-press the app icon and choose **画质与存档**. If your launcher lacks shortcuts, the data import and recovery screens also offer graphics and save controls.

- **画质与帧率** — Choose Auto, Performance (720p), Balanced (900p) or HD (1080p). Adjust anisotropic filtering, sharpening, shader warm-up, asynchronous presentation and the FPS overlay. Tap **保存设置** to apply on the next launch. The bundled runtime can display FPS but cannot cap it yet.
- **存档管理** — Export one slot or all saves. Import a ZIP from this Android build, review conflicts before overwriting and restore the previous backup if needed. Store the ZIP outside the app before uninstalling.
- **游戏数据位置** — The default directory and `Android/media` share saves. Switching leaves game files in place. Import `GameData.zip` again if the destination is empty.
- **Map gestures** — In direct touch mode, spread two fingers to zoom in, pinch to zoom out or tap with both fingers for ×.
- **下载运行环境** — Bundled runtime revision 6 includes the alignment fix for Snapdragon 870 startup crashes. On builds with a configured channel, long-press the icon or open recovery to check for updates. Downloads can resume when the server supports range requests.

### 1.1.1 · If the game closes at startup

A separate process checks system Vulkan features and surface formats before the game loads. Supported Adreno GPUs prefer bundled Turnip. Other GPUs use the system driver if it meets the requirements. **Xring O3 has not been tested on hardware.**

1. **Reopen the game** after an early crash. If the crash is detected, the next launch tries compatibility mode and switches drivers when an alternative is available. Two consecutive startup failures open recovery.
2. **Open recovery manually** by closing the game, holding the app icon on a launcher that supports shortcuts and choosing **图形与启动**. Choose **自动修复并启动** for automatic repair or **兼容模式启动** for an isolated cache, synchronous presentation and no startup shader warm-up.
3. **Return to normal mode** with **使用 Turnip** or **使用系统 Vulkan**. The app remembers a successful profile after 300 frames. **清理着色器缓存** leaves saves intact. The next launch may take longer.
4. **Report a problem** by tapping **导出诊断报告**, then tap the confirmation to share `graphics-report.txt`. It includes device, driver, startup stage and exit details. Saves and raw system logs stay on the device.

### Controls

| Control | How to use it |
|---|---|
| Standard gamepad | Use Android gamepad mode. Buttons follow physical positions. Bottom A = ×, right B = ○, left X = □, top Y = △. Start maps to OPTIONS and Select to the touchpad click. The D-pad, both sticks, L1/R1, analog L2/R2 and L3/R3 are supported. Touch the screen to return to touch controls. |
| Virtual controller | Off by default. Swipe up in the right wheel to turn on item 9, **虛擬按鍵**. Adjust transparency below the wheel, then close it to use the fixed twin sticks and buttons. You can hold multiple buttons together. Turn it off to restore taps, double taps, holds and drags on the game screen. |
| Double-tap to confirm | Double-tap the same spot on the game screen to press ○ once, even away from the cursor. If the first tap already confirmed, the second is ignored. To choose a different row, tap it once and wait for the highlight to move before tapping again. |
| Map and left stick | Taps use the point where your finger first touches the screen. Tap the cursor or its edge to press ○. Tap another unit or tile to move the cursor and confirm on arrival. Touch anywhere on the game surface to set the center of an invisible analog stick. Drag to steer. Return to center or lift to stop. Lifting after a drag never confirms. |
| Menus and weapons | Tap anywhere along a row in the map commands, main intermission menu, battle actions or weapon list. Tapping another row only moves the highlight. Tap the highlighted row to confirm with ○. Tap Change Weapon in either the support unit or counterattack action menu. You can inspect grey entries. The game determines which ones are available. |
| Command wheel | Swipe inward from the right side. The wider activation area lets you start away from the system gesture edge. Scroll the wheel to **整備操作** for unit switching, plus/minus, back and confirm. **跳過演出** sends R1 + OPTIONS for events that allow skipping. |
| Battle speed | Each cold launch starts at **1×**. High-refresh displays respect the game's requested sync interval. The wheel cycles through normal, Smart and manual 2×. Smart switches to 2× when it detects a battle. Tap the speed badge at the top to return to normal. During battle animations and dialogue, hold one finger still for half a second to fast-forward with R1 + ○. Lift to stop. Tap with two fingers to press ×. |
| Between stages | **SAVE** lets you create a new save or select an existing entry. Overwriting requires confirmation. **LOAD** lists saves newest first. Tap a row to highlight it, then tap it again or use the action button. On a controller, use the D-pad or left stick to navigate, ○ to confirm and × to go back. |
| Save and resume | Tap an empty tile and choose the mid-stage save command. Check for an overwrite prompt. Select **CONTINUE** at the title screen to resume. Home or two Back presses with the wheel closed send the game to the background. Reload your save if Android ends the process. |
| Display | Choose original 16:9, full screen or smart scaling. The saved aspect ratio applies from startup. Android controls use the screen's native resolution. On Adreno 840 with Turnip, [internal resolution](#resolution) defaults to 1080p. |

<a id="resolution"></a>

### 内部分辨率 · 内部解像度 · 내부 해상도 · Internal resolution

`Android/data/<applicationId>/files/render_scale.txt` · `scale=720` / `scale=900` / `scale=1080`

- 与 `app0/` 同级，写入上面任意一行配置后重启游戏。
- `app0/` と同じ階層に置き、上の設定を 1 つだけ書いてゲームを再起動してください。
- `app0/`와 같은 위치에 파일을 만들고 위 설정 중 하나를 한 줄로 입력한 뒤 게임을 다시 시작하세요.
- Put this file next to `app0/`, enter one of the settings above on a single line and restart the game.

### 着色器预热 · シェーダーの事前準備 · 셰이더 사전 준비 · Shader warm-up

- 每次冷启动时，游戏会先加载本机已记录且兼容的着色器和管线。进度只统计已知管线。首次遇到的新场景或特效仍可能需要编译。在 `render_scale.txt` 中单独添加一行 `shader_warmup=0` 并重启，可恢复按需或后台加载。
- コールドスタート時に、端末に保存された互換性のあるシェーダーとパイプラインを事前に読み込みます。進捗は記録済みのパイプラインのみが対象です。初めて見る場面やエフェクトではコンパイルが発生することがあります。`render_scale.txt` に `shader_warmup=0` を 1 行追加して再起動すると、必要時またはバックグラウンドでの読み込みに戻ります。
- 앱을 새로 실행할 때 기기에 저장된 호환 셰이더와 파이프라인을 미리 불러옵니다. 진행률은 기록된 파이프라인만 기준으로 합니다. 처음 보는 장면이나 효과는 추가 컴파일이 필요할 수 있습니다. `render_scale.txt`에 `shader_warmup=0`을 한 줄 추가하고 다시 실행하면 필요할 때 또는 백그라운드에서 불러옵니다.
- Each cold start preloads compatible shaders and pipelines recorded on this device. Progress covers known pipelines only. New scenes or effects may still trigger compilation. To restore on-demand or background loading, add `shader_warmup=0` on its own line in `render_scale.txt` and restart.

### 异步呈现 · 非同期表示 · 비동기 화면 표시 · Asynchronous presentation

- Turnip + Adreno 840 在常速垂直同步模式下默认启用异步呈现，最多一帧在途。若遇到显示异常，可在 `render_scale.txt` 中另起一行写入 `async_present=0`，重启后恢复同步呈现。删除该行即可恢复默认设置。
- Turnip と Adreno 840 の組み合わせでは、等速で垂直同期が有効な場合、最大 1 フレームの非同期表示を使用します。表示に問題がある場合は `render_scale.txt` に `async_present=0` を別の行に追加して再起動してください。行を削除すると初期設定に戻ります。
- Turnip과 Adreno 840을 함께 사용하면 기본 속도에서 수직 동기화가 켜져 있을 때 한 번에 한 프레임씩 비동기로 표시합니다. 화면에 문제가 있으면 `render_scale.txt`에 `async_present=0`을 별도 줄로 추가하고 다시 시작하세요. 해당 줄을 삭제하면 기본 설정으로 돌아갑니다.
- Turnip on Adreno 840 uses asynchronous presentation with one frame in flight at normal speed with VSync. For display issues, add `async_present=0` on its own line in `render_scale.txt` and restart. Remove the line to restore the default.

---

## Highlights & Engineering Achievements

- **Ahead-of-Time (AOT) Native ARM64 Execution**: Statically translates PS4 x86-64 binaries via `PS4Recomp` into native ARM64 C/C++ (`libmain.so`), avoiding dynamic JIT overhead on mobile CPUs.
- **Dual-Track Vulkan + Turnip ICD**: Uses the adapted `shadPS4` Vulkan backend with runtime Turnip (`libvulkan_freedreno.so`) loading on Adreno GPUs and automatic fallback to system Vulkan.
- **[Touch and gamepad controls](#en)** — Tap map tiles and supported menu rows, drag to move the analog stick, or use a Bluetooth or USB controller. The scrollable command wheel includes nine commands, including the optional multi-touch virtual pad.
- **Extreme Storage & Media Optimization**:
  - Seekable **Zstd-19 `.zpsarc`** VFS streaming + **720p HEVC `AMediaCodec` (`sw=0`)** hardware movie decode cut local BYOG footprint from **12 GB → 6.8 GB (-43%)**.
  - R8 + native symbol stripping keeps the Release APK at **14 MB**.
- **Native Persistence & M6.1 Hardening**: Pure-C `SaveDataDialog` for multi-slot Save/Load, `presented_touch_viewport` coordinate sync, lifecycle-safe pause/resume input state, and automated `test_release_apk.py` (8/8) BYOG content gates.

---

## Engineering Retrospective & Reusable Agent Skills

We documented the complete M0 → M6.1 journey and distilled the battle-tested methodologies into reusable **AI Agent Skills**:

- **[Engineering Retrospective (`M0 → M6.1`)](docs/engineering/porting-retrospective.md)** — Architecture diagrams, Vulkan/Turnip lessons, compression pipeline, and real-device verification gates.
- **[`skills/ps4-to-android-aot-porting`](skills/ps4-to-android-aot-porting/SKILL.md)** — End-to-end PS4 (x86-64/GCN/Orbis) → Android ARM64 AOT bring-up: 39-bit VA bounded arena, 6-pattern `HostPtr` audit, dual-track Turnip Vulkan, Orbis HLE quirks, and G0–G9 gates.
- **[`skills/aot-binary-direct-touch-bridging`](skills/aot-binary-direct-touch-bridging/SKILL.md)** — 4-round static semantic convergence on `code_NNN.s`, evidence-graded cursor offset verification, and `<0.1 ms` 3D ground-plane direct-touch memory bridging.
- **[`skills/retro-console-ui-craft`](skills/retro-console-ui-craft/SKILL.md)** — Asset forensics, retro resolution/aging alignment, and console-native UI replication.
- **[`skills/console-to-touch-ux`](skills/console-to-touch-ux/SKILL.md)** — Direct-touch inverse projection, contextual radial wheels, and 3-mode input ergonomics.
- **[`skills/game-port-perf-visual-compression`](skills/game-port-perf-visual-compression/SKILL.md)** — Seekable Zstd-19 VFS, hardware HEVC movie repack, CAS sharpening, and anti-fake-green QA gates.

---

## Build a Local BYOG Copy

> **Bring Your Own Game (BYOG)**: This repository contains **source code, build scripts, and documentation only**. It does **not** include game binaries, decrypted assets, keys, firmware, or pre-built playable APKs.

### Prerequisites
- **Host**: JDK 17, Android SDK Platform 35 & Build Tools `35.0.0`, NDK `28.2.13676358`, CMake `3.31.6`, Go toolchain.
- **Target Device**: ARM64 Android device (Android 8.0 / API 26+, Snapdragon + Turnip recommended).
- **Dependencies**:
  - `SDL3_ROOT` (ARM64 headers + `lib/libSDL3.so`) and `SDL3_SRC` (matching SDL3 source tree).
  - `ZSTD_ROOT` (compatible Zstandard source tree) and `FFMPEG_ROOT` (Android build, if enabled).
  - `TURNIP_ROOT` (directory containing `libvulkan_freedreno.so`; defaults to repo-local `third_party/turnip`).

### Optional offline import (1.2.0)

For a private build with a file picker, package the local runtime data first. The input directory must contain `guest_image.bin` next to `app0/`. Keep the output outside the checkout.

```sh
pair=$(python3 android/scripts/pack_local_data.py /path/to/local/files /path/to/private/GameData.zip)
(cd android && bash gradlew "-PsrwLocalGameArchive=$pair" :app:assembleRelease)
```

Use the same local build prerequisites and signing configuration as a regular release. The APK contains the archive's expected SHA-256 and byte count. If the archive is rebuilt, use the updated pair to rebuild the APK. Without that property, the existing manual data layout still works.

On a fresh installation, choose the intact `GameData.zip` in the Android document picker and keep the app open until verification finishes. The importer stages files before activation and refuses to overwrite existing data. Installations with the required data already in place skip the picker. Only the game image, archives, patch, movies, overlay and title metadata belong in the data ZIP. Never include save files, license files, keys, diagnostics or renderer caches.

### Updating an existing installation

When building with precompiled JNI libraries, include `libcpu_caps.so` from `android/native/cpu_caps.c` and `libstartup_probe.so` from `android/native/startup_probe.c` (link the startup probe against `android` and `vulkan`). Set `SDL3_SRC` to the version of the packaged SDL library. For in-place updates of the legacy Turnip package, use `-PsrwTurnipUpgrade=true` and the original signing key. Keep the default application ID for standard installations. Updates are disabled unless the maintainer supplies both `srwUpdateUrl` and `srwUpdatePublicKey` at build time. Feedback defaults to the upstream issue tracker. Forks can set `srwIssuesUrl` separately. See [launcher updates](docs/android-launcher-updates.md).

Keep the package name and signing key unchanged for in-place updates. The build checks the SDL release string when available to catch mismatches between Java and native code before launch.

### Compile & Package Locally

```sh
# 1. Initialize submodules
git submodule update --init --recursive

# 2. Generate local AOT C/C++ translation from your own legally obtained PS4 dump (keep local)
ps4-recomp -target android -compile=false -o build-android /path/to/your/local/eboot.bin

# 3. Build local playable R8 Release APK (unsigned unless SRW_RELEASE_* env vars are set)
#    Use --debug-key for a local test-signed release build on your own device
bash android/scripts/build_android.sh --release --debug-key
```

### Stage Your Local BYOG Data on Device
Replace `<applicationId>` with the installed package name (for example, `dev.wie.ps4recomp`). The runtime reads game data from external app storage.

```text
/sdcard/Android/data/<applicationId>/files/
├── guest_image.bin
├── render_scale.txt      (optional)
├── graphics-report.txt   (after manual export)
├── saves/                (created by the game)
└── app0/
    ├── sce_sys/param.sfo  (required for the save namespace)
    └── (your local BYOG .zpsarc / .cpk / data files)
```

The optional second game directory is `/sdcard/Android/media/<applicationId>/MoonDwellers/`. Keep `render_scale.txt` beside the active `app0/`. Saves remain in the default directory. Keep the generated image beside `app0/` when the guest opens `guest_image.bin` relative to the base directory. Existing installations using a different runtime may have a different layout. Leave working data and saves in place during an APK update.

For a **debug APK** on a development device, save and exit first. From the repository root run:

```sh
ANDROID_SERIAL='your-device-serial' AP0_DIR=/path/to/app0 PS4RECOMP_OUT_DIR=/path/to/build-android bash android/scripts/install_android.sh
```

The script reinstalls the debug APK and writes the generated image beside `app0/` in the selected external directory. It does not migrate earlier private copies. On an unpaired build, you can also transfer those two inputs manually to the path shown by the launcher and recheck. Keep the original `app0/sce_sys/param.sfo`.

### Release, R8, & CI Notes
- **GitHub CI** compiles and verifies an unsigned, **non-playable** Java/R8 shell against real SDL glue (`test_release_apk.py`). It never fetches, builds, or publishes BYOG data, translated guest code, or playable APKs.
- **Signing**: Local release signing requires all four variables (`SRW_RELEASE_KEYSTORE`, `SRW_RELEASE_STORE_PASSWORD`, `SRW_RELEASE_KEY_ALIAS`, `SRW_RELEASE_KEY_PASSWORD`); keep keystores outside the repository.
- **Never redistribute locally compiled APKs**: even without `app0/`, `libmain.so` contains statically translated guest code derived from your local dump.

---

## Credits, Special Thanks & License

> [!NOTE]
> **Special Thanks / 特别鸣谢 — [@TrombeCryB](https://github.com/TrombeCryB)**
> Huge thanks to **[@TrombeCryB](https://github.com/TrombeCryB)** for **[PR #4](https://github.com/Audrey-cn/srwog-md-android/pull/4)**, which contributed native Android Gamepad support, the interactive Save/Load picker with overwrite confirmation, the invisible analog stick, background-resume preservation, Adreno 840 Turnip 1080p & async presentation, 4-language controls documentation, and 8 automated test suites.
> Huge thanks also for **[PR #5](https://github.com/Audrey-cn/srwog-md-android/pull/5)** (double-tap Circle confirmation, stricter map and menu touch targets, standalone JVM regression tests) and **[PR #6](https://github.com/Audrey-cn/srwog-md-android/pull/6)** (optional multi-touch virtual pad with live transparency slider on wheel item nine, plus hold-R1+Circle fast-forward with release and timeout safeguards during battle playback and dialogue).
> 特别鸣谢 **[@TrombeCryB](https://github.com/TrombeCryB)** 在 **[PR #4](https://github.com/Audrey-cn/srwog-md-android/pull/4)** 中的高质量贡献：补全了 Android 原生手柄、交互式存/读档弹窗、隐形左摇杆、双击返回后台保活、Adreno 840 Turnip 1080p 与异步呈现优化、四语操作说明及 8 套自动化测试。
> 同样感谢 **[PR #5](https://github.com/Audrey-cn/srwog-md-android/pull/5)**（双击直接确认 ○、地图与菜单触点加固、JVM 回归测试）与 **[PR #6](https://github.com/Audrey-cn/srwog-md-android/pull/6)**（轮盘第 9 项可选多点虚拟按键与实时透明度滑条、战斗演出与对话中按住 R1＋○ 快进及松手/超时保护）。

- **Android ARM64 Port, Direct Touch UX & M6.1 Hardening**: **[Audrey-cn](https://github.com/Audrey-cn)**
- **Gamepad, Interactive Save Picker, Invisible Stick & Adreno 840 Async Presentation (PR #4)**: **[TrombeCryB](https://github.com/TrombeCryB)**
- **Double-Tap Circle, Touch Target Hardening (PR #5) and Optional Virtual Pad with Hold-to-Fast-Forward (PR #6)**: **[TrombeCryB](https://github.com/TrombeCryB)**
- **Upstream Foundations**: Built on [PS4Recomp](https://github.com/wie-project/PS4Recomp) (`wie-project`), with components and inspiration from `shadPS4`, `SDL3`, `Mesa Turnip`, and `OpenOrbis`.
- **License**: Source code is licensed under [GPL-2.0](LICENSE) (plus respective third-party notices). This license covers **code only** and does not grant rights to any commercial game assets or trademarks.

---

## Legal & Non-Commercial Study Disclaimer

This project is an independent, non-commercial **software preservation, AOT compilation, and mobile graphics research** study. It is not affiliated with, endorsed by, or sponsored by Bandai Namco Entertainment, B.B. Studio, or Sony Interactive Entertainment.

- Supply **only** game files you legally own.
- Do **not** commit, request, or share commercial executables, game dumps, extracted artwork, firmware, or decryption keys in issues or pull requests.

## Contact & Technical Exchange

Interested in AOT recompilation, Android Vulkan/Turnip tuning, or console-to-touch UX research? Feel free to open a GitHub Issue in this fork.

## Maintainer’s note on open research

I oppose [Anthropic’s different rules for public and internal models in LLM pretraining research](https://www.anthropic.com/news/expanding-safeguards-ai-research). I ask Anthropic and those acting on its behalf to refrain from using this project for training, evaluation, or improving Claude and Claude Code.

This is a voluntary request from the maintainer. It changes no license, grants no additional rights, and does not restrict independent developers’ choice of tools.
