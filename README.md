# windows_plus

面向 Windows 桌面的 Flutter 增强插件，把常用的 Win32 能力封装成四个互不干扰的模块：

| 模块 | 能力 |
| --- | --- |
| `WindowController` / `WindowWidget` | 无边框自定义窗口：尺寸位置、状态、样式开关、裁剪区域、光标、图标、不透明度、鼠标穿透 |
| `TrayController` | 系统托盘：图标、提示文字、右键菜单、点击事件 |
| `WebViewController` / `WebviewWidget` | 内嵌 WebView2：导航、脚本执行、JS ↔ Dart 双向调用、请求拦截、资源包虚拟站点 |
| `SystemController` | 系统对话框（打开 / 保存 / 选择文件夹）与系统已知目录（桌面、下载等） |

所有坐标与尺寸均为逻辑像素（DIP），原生侧按窗口所在显示器的 DPI 自动换算。

## 环境要求

- Windows 10 及以上
- Flutter 3.3.0+（Dart 3.3.4+）
- Visual Studio 2022，勾选「使用 C++ 的桌面开发」
- WebView2 Runtime：Windows 11 自带；Windows 10 需单独安装（也可用 `WebViewConfig.browserPath` 指定内置的固定版本运行时）

## 安装

```yaml
dependencies:
  windows_plus:
    path: ../windows_plus
```

```dart
import 'package:windows_plus/windows_plus.dart';
```

## 快速开始

用 `WindowWidget` 接管窗口：去掉系统边框、套上圆角标题栏，再在内部放业务界面。

```dart
import 'package:flutter/material.dart';
import 'package:windows_plus/windows_plus.dart';

void main() => runApp(const MyApp());

class MyApp extends StatelessWidget {
  const MyApp({super.key});

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      debugShowCheckedModeBanner: false,
      color: Colors.transparent,
      theme: ThemeData(scaffoldBackgroundColor: Colors.transparent),
      home: WindowWidget(
        title: '我的应用',
        subTitle: '自定义标题栏',
        width: 960,
        height: 640,
        minWidth: 720,
        minHeight: 480,
        cornerRadius: 10,
        child: Scaffold(
          backgroundColor: Colors.white,
          body: Center(child: Text('Hello windows_plus')),
        ),
      ),
    );
  }
}
```

`WindowWidget` 构造参数：

| 参数 | 说明 |
| --- | --- |
| `title` / `subTitle` | 自绘标题栏的标题与副标题 |
| `icon` | 标题栏左侧图标（Widget） |
| `width` / `height` | 初始窗口尺寸 |
| `cornerRadius` | 窗口圆角半径 |
| `topMost` | 是否始终置顶 |
| `showInTaskbar` | 是否在任务栏显示 |
| `center` | 是否在创建时居中到工作区 |
| `transparentBackground` | 是否启用透明背景（配合 `MaterialApp.color: Colors.transparent`） |
| `minWidth` / `minHeight` / `maxWidth` / `maxHeight` | 尺寸限制 |
| `titleBarHeight` | 标题栏高度 |
| `resizeEdgeThickness` / `resizeCornerSize` | 边缘 / 角落拖拽缩放的热区 |
| `onStateChange` | 最大化状态、窗口尺寸与位置变化回调 |

## 窗口控制

### 查询

```dart
final int hwnd = await WindowController.getHwnd();
final double scale = await WindowController.getDpiScale();
final Rect desktop = await WindowController.getDesktopSize();
final Rect workArea = await WindowController.getWorkAreaSize();
final Size size = await WindowController.getSize();
final Size clientSize = await WindowController.getClientSize();
final Offset position = await WindowController.getPosition();
final Offset cursor = await WindowController.getCursorPosition();
final String title = await WindowController.getTitle();
final Map<String, bool> flags = await WindowController.getStyleFlags();
```

`getDesktopSize()` 返回显示器完整范围，`getWorkAreaSize()` 去掉任务栏等系统保留区域。

### 尺寸与位置

```dart
await WindowController.setSize(900, 700);
await WindowController.setClientSize(880, 660);
await WindowController.setPosition(80, 80);
await WindowController.setRect(60, 60, 860, 640);
await WindowController.setBounds(const Rect.fromLTWH(120, 120, 900, 700));
await WindowController.center();
await WindowController.setMinSize(720, 520);
await WindowController.setMaxSize(0, 0); // 0 表示不限制
```

### 状态

```dart
await WindowController.maximize();
await WindowController.minimize();
await WindowController.restore();
await WindowController.setVisible(false);
await WindowController.setTopMost(true);
await WindowController.setFullscreen(true);
await WindowController.setOpacity(200);
await WindowController.bringToTop();
await WindowController.bringToBottom();
await WindowController.toForeground();
await WindowController.changeZOrder(bottom: bottomHwnd, top: topHwnd);
await WindowController.close(); // 仅隐藏窗口
```

### 样式开关

```dart
await WindowController.setNoBorder(true);
await WindowController.setResizable(true);
await WindowController.setTitleBar(false);
await WindowController.setSystemMenu(false);
await WindowController.setMinButton(false);
await WindowController.setMaxButton(false);
await WindowController.setCloseButton(false);
await WindowController.setClipChildren(true);
await WindowController.setClipSiblings(true);
await WindowController.setTransparentBackground(true);
await WindowController.setShowInTaskbar(false);
await WindowController.setBorderRadius(10);
```

`setNoBorder(true)` 会移除标题栏、边框与系统菜单并切换为弹出式窗口，同时保留任务栏图标；`setCloseButton(false)` 会把系统菜单的「关闭」置灰并拦截 `SC_CLOSE`（含 Alt+F4）。

### 裁剪区域

窗口可以裁剪成任意形状，区域外的部分不绘制、鼠标事件穿透到下层窗口。

```dart
// 圆角矩形
await WindowController.setWindowRgn(
  WindowRegion.roundRect(x: 0, y: 0, w: 1200, h: 800, rx: 48, ry: 48),
);

// 椭圆
await WindowController.setWindowRgn(
  WindowRegion.ellipse(x: 0, y: 0, w: 800, h: 600),
);

// 多边形（菱形）
await WindowController.setWindowRgn(WindowRegion.polygon(const <Offset>[
  Offset(400, 0), Offset(800, 300), Offset(400, 600), Offset(0, 300),
]));

// 组合：整块矩形中间挖掉一个椭圆
await WindowController.setWindowRgn(WindowRegion.combine('diff', <WindowRegion>[
  WindowRegion.rect(x: 0, y: 0, w: 800, h: 600),
  WindowRegion.ellipse(x: 200, y: 100, w: 400, h: 400),
]));

// 传 List 时自动取并集；传 null 恢复矩形窗口
await WindowController.setWindowRgn(null);
```

> 裁剪区域按物理像素计算，逻辑尺寸需要乘以 `getDpiScale()`。

### 光标与图标

```dart
await WindowController.setCursor(WindowCursor.hand);

// 从文件加载（仅 .ico 等 LoadImage 支持的格式）
await WindowController.setIcon(r'C:\icons\app.ico', small: false);

// 直接从 Flutter 资源加载，无需落盘
final ByteData data = await rootBundle.load('assets/icon.ico');
await WindowController.setIconFromBytes(
  data.buffer.asUint8List(data.offsetInBytes, data.lengthInBytes),
  small: true,
);
```

`small: true` 设置标题栏 / 任务栏图标，`small: false` 设置 Alt+Tab 用的大图标。

`WindowCursor` 可选值：`arrow`、`hand`、`ibeam`、`wait`、`cross`、`help`、`sizeNS`、`sizeWE`、`sizeNWSE`、`sizeNESW`、`sizeAll`、`appStarting`、`no`。

### 鼠标穿透

```dart
await WindowController.setClickThrough(true);
final bool enabled = await WindowController.isClickThrough();
```

开启后窗口不再接收鼠标事件，建议配合定时器或热键恢复，避免窗口彻底不可操作。

## 系统托盘

```dart
final ByteData data = await rootBundle.load('assets/icon.ico');
await TrayController.create(
  bytes: data.buffer.asUint8List(data.offsetInBytes, data.lengthInBytes),
  tip: '我的应用',
);

await TrayController.setMenuItems(<TrayMenuItem>[
  const TrayMenuItem(id: 'show', text: '显示主窗口', bold: true),
  const TrayMenuItem.separator(),
  TrayMenuItem(id: 'top', text: '窗口置顶', checked: topMost),
  TrayMenuItem(
    id: 'theme',
    text: '主题',
    children: <TrayMenuItem>[
      TrayMenuItem(id: 'light', text: '浅色', radioCheck: true, checked: true),
      TrayMenuItem(id: 'dark', text: '深色', radioCheck: true),
    ],
  ),
  const TrayMenuItem(id: 'disabled', text: '不可用', disabled: true),
  const TrayMenuItem(id: 'newcol', text: '新列', barBreak: true),
  const TrayMenuItem.separator(),
  const TrayMenuItem(id: 'exit', text: '退出'),
]);

TrayController.events.listen((TrayEvent event) async {
  switch (event.type) {
    case TrayEventType.rightClick:
      // 注册了事件接收端后原生侧不再自动弹菜单，需要主动弹出
      await TrayController.showContextMenu();
      break;
    case TrayEventType.click:
    case TrayEventType.doubleClick:
      await WindowController.setVisible(true);
      await WindowController.toForeground();
      break;
    case TrayEventType.menuItem:
      if (event.itemId == 'exit') {
        await TrayController.destroy();
        await WindowController.close();
      }
      break;
  }
});
```

`TrayMenuItem` 字段：

| 字段 | 说明 |
| --- | --- |
| `id` | 点击后随事件回传的标识，分隔线无需设置 |
| `text` | 显示文本 |
| `separator` | 是否为分隔线（可用 `TrayMenuItem.separator()`） |
| `disabled` | 是否置灰 |
| `checked` | 是否显示勾选标记 |
| `bold` | 是否加粗（默认项） |
| `radioCheck` | 是否使用单选圆点样式 |
| `barBreak` | 是否另起一列 |
| `children` | 子菜单项 |

其他方法：`show()`、`hide()`、`isVisible()`、`setTip()`、`setIcon(path:, bytes:, width:, height:)`、`setMenuItems()`、`showContextMenu()`、`destroy()`。

> 托盘在进程内是单例，`create()` 后必须先 `destroy()` 才能再次创建；`create({path, bytes})` 都为空时使用系统默认图标。

## WebView2

### 创建与布局

```dart
final WebViewController controller = await WebViewController.create(
  config: const WebViewConfig(
    initialUrl: 'https://flutter.dev',
    devToolsEnabled: true,
    consoleEnabled: true,
  ),
);

// WebviewWidget 只负责占位并把区域同步给原生子窗口，必须有确定尺寸
SizedBox(
  height: 320,
  child: WebviewWidget(
    controller: controller,
    onEvent: (WebViewEvent event) => debugPrint('${event.type}'),
    onError: (Object error) => debugPrint('$error'),
  ),
);
```

### 显示与鼠标穿透

```dart
await controller.setVisible(false);          // 隐藏原生子窗口
final bool visible = await controller.isVisible();

await controller.setClickThrough(true);      // 鼠标事件穿透到下层 Flutter 内容
final bool through = await controller.isClickThrough();
```

`setClickThrough(true)` 与 `WindowController.setClickThrough` 用同一套做法：给容器窗口加上 `WS_EX_LAYERED | WS_EX_TRANSPARENT`，并在命中测试中返回 `HTTRANSPARENT`。系统在做命中测试时会跳过整个容器窗口，鼠标点击、滚轮、悬停都不再由 WebView 处理，而是落到下层的 Flutter 控件上（页面内部交互随之失效）。适合做"浮层预览"、"背景展示"这类只需要看不需要点的场景；关闭后恢复正常交互。

> 不要给 WebView2 的内部子窗口批量加 `WS_EX_TRANSPARENT`：那些窗口承载 DirectComposition 合成内容，改动样式会让画面直接消失。只改容器窗口即可。

`WebViewConfig` 字段：

| 字段 | 默认 | 说明 |
| --- | --- | --- |
| `browserPath` | `null` | 内置 WebView2 Runtime 目录，为空则用系统安装的运行时 |
| `userDataDir` | `null` | 用户数据目录，默认为 exe 目录下的 `windows_plus_webview` |
| `initialUrl` | `null` | 创建后自动导航的地址 |
| `additionalBrowserArguments` | `null` | 额外的浏览器启动参数 |
| `disableWebSecurity` | `false` | 关闭同源策略（追加 `--disable-web-security`） |
| `devToolsEnabled` | `true` | 允许开发者工具 |
| `consoleEnabled` | `true` | 转发页面 console 输出到 Dart |
| `statusBarEnabled` | `false` | 显示状态栏 |
| `defaultContextMenusEnabled` | `true` | 允许默认右键菜单 |
| `zoomControlEnabled` | `false` | 允许 Ctrl+滚轮缩放 |
| `scriptEnabled` | `true` | 允许页面执行脚本 |
| `webMessageEnabled` | `true` | 允许 `postMessage` 通信 |
| `transparentBackground` | `false` | 透明背景 |

### 导航与页面操作

```dart
await controller.navigate('https://flutter.dev');
await controller.navigateToString('<html><body>Hello</body></html>');
await controller.goBack();
await controller.goForward();
await controller.reload();
await controller.stop();
await controller.openDevTools();

final String source = await controller.getSource();
final String title = await controller.getDocumentTitle();
final String version = await controller.getBrowserVersion();
```

### 脚本与消息

```dart
// 执行脚本，返回结果的 JSON 文本
final String result = await controller.executeScript(
  "document.title + ' / ' + location.href",
);

// 每个文档创建后自动执行
await controller.addScriptOnDocumentCreated("window.__injected = true;");

// 向页面发送 JSON 消息（页面用 chrome.webview.addEventListener('message') 接收）
await controller.postWebMessage('{"from":"dart"}');
await controller.postWebMessageToAllFrames('{"broadcast":true}');
```

### JS 调用 Dart

```dart
// 有处理函数：页面调用后由 Dart 立即回应，页面拿到 Promise 结果
await controller.bindMethod('getVersion', (List<Object?> args) {
  return <String, Object?>{'version': '1.0.0', 'args': args};
});

// 无处理函数：调用进入 nativeCalls 流，由 Dart 手动回应
await controller.bindMethod('manualCall');
controller.nativeCalls.listen((WebViewNativeCall call) async {
  await call.resolve(<String, Object?>{'ok': true});
});

await controller.unbindMethod('getVersion');
final List<String> bound = await controller.getBoundMethods();
```

页面侧通过 `window.native.<方法名>(...)` 调用，返回 Promise：

```javascript
const result = await window.native.getVersion({ from: 'js' });
```

### 请求拦截与响应监听

```dart
// 只有命中过滤器的请求才会进入拦截流程
await controller.addWebResourceRequestedFilter(
  'https://api.example.com/*',
);
await controller.setRequestInterception(true);

controller.requests.listen((WebViewRequest request) async {
  if (request.url.contains('/api/')) {
    await request.respond(
      headers: const <String, String>{'Content-Type': 'application/json'},
      body: WebViewController.strToBytes('{"ok":true}'),
    );
  } else {
    await request.allow();
  }
});

// 只读观察响应，无法修改内容
await controller.setResponseObserving(true);
controller.responses.listen((WebViewResponse response) {
  debugPrint('${response.statusCode} ${response.url}');
});
```

> 被拦截的请求在原生侧处于挂起状态，必须调用 `allow()`、`respond()` 或 `block()` 之一，否则页面加载会一直停在该请求上。

### 用资源包当虚拟站点（AssetService）

`AssetService` 把 `rootBundle` 里的目录映射成 `http://<hostName>` 站点，让页面能使用相对路径、同源 `fetch`、`localStorage` 等能力，无需额外起 HTTP 服务器。

```dart
final AssetService service =
    AssetService(hostName: 'app.test', prefix: 'assets/html');

await service.addFilter(controller);        // 1. 注册 http://app.test/* 过滤器
await controller.setRequestInterception(true); // 2. 开启拦截

controller.requests.listen((WebViewRequest request) async {
  // 3. 命中的请求由资源包作答，未命中的放行
  if (!await service.handleRequest(request)) {
    await request.allow();
  }
});

await controller.navigate(service.getUrl('/index.html'));
```

`handleRequest` 会依次尝试：按路径读取资源 → 补 `/index.html` 或 `.html` → 兜底 404 文本响应；返回 `false` 表示 URL 不属于该虚拟站点。

> WebView2 是独立的原生子窗口，始终浮在 Flutter 内容之上：覆盖在它上方的弹窗、菜单会被遮挡，需要临时 `setVisible(false)` 或把 `WebviewWidget.visible` 置为 `false`。`WebviewWidget` 每帧同步占位区域，因此可以放在可滚动容器中跟随滚动。
>
> 控件默认开启 `clipToVisibleArea`：每帧把占位区域与祖先裁剪链（滚动视口、`ClipRect`/`ClipRRect` 等）求交，只把可见部分下发为原生窗口的窗口区域，滚出可见范围的部分既不绘制也不响应鼠标。裁剪只支持矩形，圆角裁剪（`ClipRRect`）会退化为其外接矩形；需要精确圆角时请自行处理或关闭该开关。

## 系统能力

### 文件与文件夹对话框

```dart
// 单选
final List<String> files = await SystemController.openFileDialog(
  title: '选择图片',
  filters: const <FileFilter>[
    FileFilter(name: '图片', spec: '*.png;*.jpg;*.jpeg'),
    FileFilter(name: '全部文件', spec: '*.*'),
  ],
);

// 多选
final List<String> selected = await SystemController.openFileDialog(
  title: '选择多个文件',
  multiSelect: true,
);

// 保存
final String? path = await SystemController.saveFileDialog(
  title: '保存文件',
  defaultFilename: 'demo.txt',
  filters: const <FileFilter>[FileFilter(name: '文本', spec: '*.txt')],
);

// 选择文件夹
final String? folder = await SystemController.selectFolderDialog(
  title: '选择文件夹',
);
```

打开对话框基于 `GetOpenFileNameW`，保存基于 `GetSaveFileNameW`（覆盖已有文件时自动确认），选择文件夹基于 Vista+ 的 `IFileDialog`。取消或失败时返回空列表 / `null`。

### 系统已知目录

```dart
final String? desktop = await SystemController.getPath(SystemFolder.desktop);
final Map<SystemFolder, String> all = await SystemController.getPaths();
```

| 枚举值 | 目录 |
| --- | --- |
| `desktop` | 桌面 |
| `documents` | 文档 |
| `downloads` | 下载 |
| `music` | 音乐 |
| `pictures` | 图片 |
| `videos` | 视频 |
| `home` | 用户主目录 |
| `appData` | 漫游应用数据（`%APPDATA%`） |
| `localAppData` | 本地应用数据（`%LOCALAPPDATA%`） |
| `programData` | 程序公共数据（`%PROGRAMDATA%`） |
| `public` | 公共目录 |
| `startup` | 启动目录 |
| `programFiles` | 程序安装目录 |
| `windows` | Windows 目录 |
| `system` | 系统目录（System32） |
| `temp` | 临时目录 |

路径通过 `SHGetKnownFolderPath` 解析，无法解析的目录不会出现在 `getPaths()` 的结果中。

## 示例应用

`example/` 是一个覆盖全部功能的演示程序：

```powershell
cd example
flutter run -d windows
```

四个标签页分别演示：

- **窗口控制**：信息查询、尺寸位置、状态切换、不透明度、样式开关、圆角与裁剪区域、光标与图标、鼠标穿透
- **系统能力**：打开 / 保存 / 选择文件夹对话框、系统目录查询
- **系统托盘**：创建销毁、显示隐藏、图标与提示、完整菜单（勾选 / 单选 / 子菜单 / 禁用 / 分隔线 / 新列）与事件处理
- **WebView**：生命周期、导航、内联 HTML、JS ↔ Dart 双向调用、消息收发、请求拦截与伪造响应、资源包虚拟站点

示例用到的资源：`assets/icon.ico`（窗口与托盘图标）、`assets/html/index.html`（由 `AssetService` 提供的本地页面）。

## 项目结构

```
windows_plus/
├─ lib/
│  ├─ windows_plus.dart        # 统一导出
│  ├─ window_controller.dart   # 窗口控制
│  ├─ window_widget.dart       # 自绘标题栏窗口壳
│  ├─ tray_controller.dart     # 系统托盘
│  ├─ webview_controller.dart  # WebView2 + AssetService
│  ├─ webview_widget.dart      # WebView2 占位控件
│  └─ system_controller.dart   # 系统对话框与目录
├─ windows/
│  ├─ CMakeLists.txt
│  └─ src/
│     ├─ windows_plus_plugin.cpp  # 注册各控制器
│     ├─ window_controller.*
│     ├─ tray_controller.*
│     ├─ webview_controller.*
│     ├─ system_controller.*
│     └─ utils.h
└─ example/                    # 全功能演示
```

## 常见问题

**中文路径 / 文本乱码**
原生侧统一用宽字符 API，并依赖 `windows/CMakeLists.txt` 中的 `/utf-8` 编译选项；跨语言传递一律走 UTF-8 转换，请勿移除该编译选项。

**对话框没有模态效果**
对话框父窗口取的是 Flutter 顶层窗口（`GetAncestor(GA_ROOT)`），若嵌在自定义子窗口里需要自行保证父窗口有效。

**WebView2 启动失败**
先确认系统已安装 WebView2 Runtime；分发内置固定版本运行时可通过 `WebViewConfig.browserPath` 指定目录。

**开启鼠标穿透后窗口点不到**
穿透只影响鼠标事件，请准备恢复入口（定时器、热键或托盘菜单），示例中开启了 5 秒后自动恢复。

**托盘退出后进程仍在**
`TrayController.destroy()` 只销毁托盘图标，退出应用还需要 `WindowController.close()` 或结束进程。

**widget 测试里 `pumpAndSettle` 超时**
`WebviewWidget` 每帧都会同步占位区域，测试中请用 `pump()` 推进固定帧数。