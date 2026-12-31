import 'package:flutter/services.dart';

/// 裁剪区域描述
///
/// 多个区域可以组成 List 传入 [WindowController.setWindowRgn]，原生侧自动取并集。
class WindowRegion {
  const WindowRegion._(this._config);

  final Map<String, Object?> _config;

  Map<String, Object?> toMap() => _config;

  /// 矩形
  static WindowRegion rect({
    required int x,
    required int y,
    required int w,
    required int h,
  }) =>
      WindowRegion._({'type': 'rect', 'x': x, 'y': y, 'w': w, 'h': h});

  /// 圆角矩形
  static WindowRegion roundRect({
    required int x,
    required int y,
    required int w,
    required int h,
    int rx = 0,
    int ry = 0,
  }) =>
      WindowRegion._({
        'type': 'roundRect',
        'x': x,
        'y': y,
        'w': w,
        'h': h,
        'rx': rx,
        'ry': ry,
      });

  /// 椭圆
  static WindowRegion ellipse({
    required int x,
    required int y,
    required int w,
    required int h,
  }) =>
      WindowRegion._({'type': 'ellipse', 'x': x, 'y': y, 'w': w, 'h': h});

  /// 多边形
  static WindowRegion polygon(List<Offset> points) => WindowRegion._({
        'type': 'polygon',
        'points':
            points.map((Offset p) => <num>[p.dx, p.dy]).toList(growable: false),
      });

  /// 区域组合
  ///
  /// [op] 取值：`union`（并集）、`intersect`（交集）、`diff`（差集）、`xor`（异或）
  static WindowRegion combine(String op, List<WindowRegion> regions) =>
      WindowRegion._({
        'type': 'combine',
        'op': op,
        'regions': regions.map((WindowRegion r) => r.toMap()).toList(),
      });
}

/// 系统光标样式
///
/// 对应 Win32 的 `IDC_*` 光标，可通过 [WindowController.setCursor] 应用。
enum WindowCursor {
  /// 标准箭头
  arrow('arrow'),

  /// 手形（链接）
  hand('hand'),

  /// 文本输入
  ibeam('ibeam'),

  /// 等待（沙漏）
  wait('wait'),

  /// 十字准星
  cross('cross'),

  /// 帮助（箭头 + 问号）
  help('help'),

  /// 垂直调整大小
  sizeNS('sizeNS'),

  /// 水平调整大小
  sizeWE('sizeWE'),

  /// 对角调整大小（左上 - 右下）
  sizeNWSE('sizeNWSE'),

  /// 对角调整大小（右上 - 左下）
  sizeNESW('sizeNESW'),

  /// 移动
  sizeAll('sizeAll'),

  /// 后台运行（箭头 + 沙漏）
  appStarting('appStarting'),

  /// 禁止
  no('no');

  const WindowCursor(this.value);

  /// 传给原生侧的名称
  final String value;
}

/// 窗口控制器
///
/// 坐标与尺寸统一使用逻辑像素（DIP），与 Flutter 的坐标系一致；
/// 原生侧按窗口所在显示器的 DPI 自动换算为物理像素。
///
/// 仅 Windows 平台可用，其他平台调用会抛 [MissingPluginException]。
class WindowController {
  const WindowController._();

  static const MethodChannel _channel = MethodChannel('widget_window');

  // ── 查询 ──

  /// 获取窗口句柄
  static Future<int> getHwnd() async =>
      await _channel.invokeMethod<int>('getHwnd') ?? 0;

  /// 是否为子控件
  static Future<bool> isChild() async =>
      await _channel.invokeMethod<bool>('isChild') ?? false;

  /// 当前窗口所在显示器的缩放系数（DPI / 96）
  static Future<double> getDpiScale() async =>
      await _channel.invokeMethod<double>('getDpiScale') ?? 1.0;

  /// 桌面尺寸，即窗口所在显示器的完整范围（含任务栏区域）。
  ///
  /// 返回值为逻辑像素（DIP），坐标以显示器左上角为原点。
  /// 多显示器环境下取窗口当前所在的显示器。
  static Future<Rect> getDesktopSize() => _queryMonitorRect('getDesktopSize');

  /// 工作区尺寸，即桌面去掉任务栏等系统保留区域后的可用范围。
  ///
  /// 常用于无边框窗口最大化：让窗口铺满工作区而不是全屏。
  static Future<Rect> getWorkAreaSize() => _queryMonitorRect('getWorkAreaSize');

  static Future<Rect> _queryMonitorRect(String method) async {
    final Map<Object?, Object?>? map =
        await _channel.invokeMapMethod<Object?, Object?>(method);
    if (map == null) {
      return Rect.zero;
    }
    num read(String key) => (map[key] as num?) ?? 0;
    return Rect.fromLTWH(
      read('x').toDouble(),
      read('y').toDouble(),
      read('width').toDouble(),
      read('height').toDouble(),
    );
  }

  // ── 关闭 / Z 序 / 激活 ──

  /// 关闭窗口（仅隐藏，不销毁）
  static Future<void> close() => _channel.invokeMethod<void>('close');

  /// 提升到 Z 序顶部（单次置顶）
  static Future<void> bringToTop() => _channel.invokeMethod<void>('bringToTop');

  /// 降到 Z 序底部
  static Future<void> bringToBottom() =>
      _channel.invokeMethod<void>('bringToBottom');

  /// 改变两个窗口的 Z 序，[bottom] 位于 [top] 之下
  static Future<void> changeZOrder({
    required int bottom,
    required int top,
  }) =>
      _channel.invokeMethod<void>(
        'changeZOrder',
        <String, Object?>{'bottom': bottom, 'top': top},
      );

  /// 激活窗口并置于前台
  ///
  /// 窗口处于最小化状态时会先还原再置前。
  static Future<void> toForeground() =>
      _channel.invokeMethod<void>('toForeground');

  // ── 鼠标穿透 ──

  /// 设置鼠标穿透，true 时鼠标事件透传到下层窗口
  static Future<void> setClickThrough(bool enable) =>
      _channel.invokeMethod<void>(
        'setClickThrough',
        <String, Object?>{'enable': enable},
      );

  /// 是否鼠标穿透
  static Future<bool> isClickThrough() async =>
      await _channel.invokeMethod<bool>('isClickThrough') ?? false;

  // ── 裁剪区域 ──

  /// 设置窗口裁剪区域，[region] 为 null 时移除裁剪恢复矩形窗口。
  ///
  /// 区域外的部分不可见、不绘制，鼠标穿透到下层窗口。
  /// 支持传入单个 [WindowRegion] 或 `List<WindowRegion>`（多个取并集）。
  static Future<void> setWindowRgn(Object? region, {bool repaint = true}) {
    final Object? config;
    if (region is WindowRegion) {
      config = region.toMap();
    } else if (region is List<WindowRegion>) {
      config = region.map((WindowRegion r) => r.toMap()).toList();
    } else if (region is Map<String, Object?> || region == null) {
      config = region;
    } else {
      throw ArgumentError(
          'region 只支持 WindowRegion / List<WindowRegion> / null');
    }
    return _channel.invokeMethod<void>(
      'setWindowRgn',
      <String, Object?>{'region': config, 'repaint': repaint},
    );
  }

  /// 设置窗口圆角半径（逻辑像素），0 表示无圆角
  static Future<void> setBorderRadius(int radius) =>
      _channel.invokeMethod<void>(
        'setBorderRadius',
        <String, Object?>{'radius': radius},
      );

  // ── 窗口样式 / 外观 ──

  /// 读取窗口样式相关的开关状态，键与各设置方法一一对应：
  /// `noBorder`、`resizable`、`titleBar`、`systemMenu`、`minButton`、
  /// `maxButton`、`closeButton`、`clipChildren`、`clipSiblings`、
  /// `transparentBackground`、`showInTaskbar`、`cursor`。
  static Future<Map<String, bool>> getStyleFlags() async {
    final Map<Object?, Object?>? map =
        await _channel.invokeMapMethod<Object?, Object?>('getStyleFlags');
    if (map == null) {
      return <String, bool>{};
    }
    return map.map<String, bool>(
      (Object? key, Object? value) =>
          MapEntry<String, bool>(key.toString(), value == true),
    );
  }

  /// 设置无边框模式
  ///
  /// 开启后移除标题栏、边框、系统菜单及最大化/最小化按钮并切换为弹出式窗口，
  /// 同时保持任务栏图标。关闭时还原开启前的样式。
  static Future<void> setNoBorder(bool enable) => _channel.invokeMethod<void>(
        'setNoBorder',
        <String, Object?>{'enable': enable},
      );

  /// 设置是否可拖拽边框调整大小
  static Future<void> setResizable(bool enable) => _channel.invokeMethod<void>(
        'setResizable',
        <String, Object?>{'enable': enable},
      );

  /// 设置是否显示标题栏
  static Future<void> setTitleBar(bool enable) => _channel.invokeMethod<void>(
        'setTitleBar',
        <String, Object?>{'enable': enable},
      );

  /// 设置是否显示系统菜单（双击标题栏最大化、Alt+空格菜单等）
  static Future<void> setSystemMenu(bool enable) => _channel.invokeMethod<void>(
        'setSystemMenu',
        <String, Object?>{'enable': enable},
      );

  /// 设置是否显示最小化按钮（需同时启用系统菜单才可见）
  static Future<void> setMinButton(bool enable) => _channel.invokeMethod<void>(
        'setMinButton',
        <String, Object?>{'enable': enable},
      );

  /// 设置是否显示最大化按钮（需同时启用系统菜单才可见）
  static Future<void> setMaxButton(bool enable) => _channel.invokeMethod<void>(
        'setMaxButton',
        <String, Object?>{'enable': enable},
      );

  /// 设置关闭按钮是否可用
  ///
  /// Win32 不支持单独隐藏关闭按钮，原生侧会把系统菜单中的“关闭”置灰，
  /// 并拦截 `WM_SYSCOMMAND` 的 `SC_CLOSE`（含 Alt+F4），使窗口无法通过关闭按钮关闭。
  static Future<void> setCloseButton(bool enable) =>
      _channel.invokeMethod<void>(
        'setCloseButton',
        <String, Object?>{'enable': enable},
      );

  /// 设置是否裁剪子窗口占用的区域（WS_CLIPCHILDREN）
  static Future<void> setClipChildren(bool enable) =>
      _channel.invokeMethod<void>(
        'setClipChildren',
        <String, Object?>{'enable': enable},
      );

  /// 设置是否裁剪兄弟窗口重叠的区域（WS_CLIPSIBLINGS）
  static Future<void> setClipSiblings(bool enable) =>
      _channel.invokeMethod<void>(
        'setClipSiblings',
        <String, Object?>{'enable': enable},
      );

  /// 设置背景是否透明
  ///
  /// 开启后不再用窗口类背景画刷擦除背景，由 Flutter 自行绘制；
  /// 子控件场景下会同时加上 `WS_EX_TRANSPARENT`。
  static Future<void> setTransparentBackground(bool enable) =>
      _channel.invokeMethod<void>(
        'setTransparentBackground',
        <String, Object?>{'enable': enable},
      );

  /// 设置是否在任务栏显示窗口按钮
  static Future<void> setShowInTaskbar(bool show) =>
      _channel.invokeMethod<void>(
        'setShowInTaskbar',
        <String, Object?>{'show': show},
      );

  /// 设置窗口光标样式
  static Future<void> setCursor(WindowCursor cursor) =>
      _channel.invokeMethod<void>(
        'setCursor',
        <String, Object?>{'cursor': cursor.value},
      );

  /// 从文件加载图标并应用到窗口
  ///
  /// [small] 为 true 时设置小图标（标题栏/任务栏），否则设置大图标（Alt+Tab）。
  /// [width]、[height] 为 0 时使用图标文件自身的默认尺寸。
  /// 仅支持 `.ico` 等 `LoadImage` 可识别的格式，路径不可用时抛出 [PlatformException]。
  static Future<void> setIcon(
    String path, {
    bool small = false,
    int width = 0,
    int height = 0,
  }) =>
      _channel.invokeMethod<void>('setIcon', <String, Object?>{
        'path': path,
        'small': small,
        'width': width,
        'height': height,
      });

  /// 从内存中的 `.ico` 数据加载图标并应用到窗口
  ///
  /// 适合直接使用 Flutter 资源（`rootBundle.load`）中的图标数据，
  /// 免去把图标先写入磁盘。其余参数含义同 [setIcon]。
  static Future<void> setIconFromBytes(
    Uint8List bytes, {
    bool small = false,
    int width = 0,
    int height = 0,
  }) =>
      _channel.invokeMethod<void>('setIcon', <String, Object?>{
        'bytes': bytes,
        'small': small,
        'width': width,
        'height': height,
      });

  // ── 标题 ──

  /// 设置窗口标题
  static Future<void> setTitle(String title) => _channel.invokeMethod<void>(
        'setTitle',
        <String, Object?>{'title': title},
      );

  /// 获取窗口标题
  static Future<String> getTitle() async =>
      await _channel.invokeMethod<String>('getTitle') ?? '';

  // ── 尺寸 / 位置 ──

  /// 设置窗口尺寸（含边框）
  static Future<void> setSize(
    int width,
    int height, {
    bool repaint = true,
  }) =>
      _channel.invokeMethod<void>('setSize', <String, Object?>{
        'width': width,
        'height': height,
        'repaint': repaint,
      });

  /// 设置客户区尺寸（不含边框），即 Flutter 内容区域大小
  static Future<void> setClientSize(int width, int height) =>
      _channel.invokeMethod<void>(
        'setClientSize',
        <String, Object?>{'width': width, 'height': height},
      );

  /// 获取窗口尺寸（含边框）
  static Future<Size> getSize() async {
    final Map<Object?, Object?>? map =
        await _channel.invokeMapMethod<Object?, Object?>('getSize');
    return Size(
      (map?['width'] as num? ?? 0).toDouble(),
      (map?['height'] as num? ?? 0).toDouble(),
    );
  }

  /// 获取客户区尺寸
  static Future<Size> getClientSize() async {
    final Map<Object?, Object?>? map =
        await _channel.invokeMapMethod<Object?, Object?>('getClientSize');
    return Size(
      (map?['width'] as num? ?? 0).toDouble(),
      (map?['height'] as num? ?? 0).toDouble(),
    );
  }

  /// 设置窗口位置（左上角坐标）
  static Future<void> setPosition(int x, int y) => _channel.invokeMethod<void>(
        'setPosition',
        <String, Object?>{'x': x, 'y': y},
      );

  /// 获取窗口位置（左上角坐标）
  static Future<Offset> getPosition() async {
    final Map<Object?, Object?>? map =
        await _channel.invokeMapMethod<Object?, Object?>('getPosition');
    return Offset(
      (map?['x'] as num? ?? 0).toDouble(),
      (map?['y'] as num? ?? 0).toDouble(),
    );
  }

  /// 获取光标在屏幕坐标系中的位置（逻辑像素）
  static Future<Offset> getCursorPosition() async {
    final Map<Object?, Object?>? map =
        await _channel.invokeMapMethod<Object?, Object?>('getCursorPosition');
    return Offset(
      (map?['x'] as num? ?? 0).toDouble(),
      (map?['y'] as num? ?? 0).toDouble(),
    );
  }

  /// 同时设置位置与尺寸
  static Future<void> setRect(int x, int y, int width, int height) =>
      _channel.invokeMethod<void>('setRect', <String, Object?>{
        'x': x,
        'y': y,
        'width': width,
        'height': height,
      });

  /// 同时设置窗口位置与尺寸。
  ///
  /// 位置与尺寸在同一次原生调用中生效，不会出现"先移动后改尺寸"的中间态，
  /// 适合拖动窗口边缘缩放时逐帧调用。
  ///
  /// [bounds] 为逻辑像素（DIP），与 Flutter 坐标系一致。
  static Future<void> setBounds(Rect bounds, {bool repaint = true}) =>
      _channel.invokeMethod<void>('setBounds', <String, Object?>{
        'x': bounds.left.round(),
        'y': bounds.top.round(),
        'width': bounds.width.round(),
        'height': bounds.height.round(),
        'repaint': repaint,
      });

  /// 在当前显示器工作区居中
  static Future<void> center() => _channel.invokeMethod<void>('center');

  // ── 置顶 / 全屏 ──

  /// 设置始终置顶
  static Future<void> setTopMost(bool topMost) => _channel.invokeMethod<void>(
        'setTopMost',
        <String, Object?>{'topMost': topMost},
      );

  /// 设置全屏（无边框覆盖当前显示器）
  static Future<void> setFullscreen(bool fullscreen) =>
      _channel.invokeMethod<void>(
        'setFullscreen',
        <String, Object?>{'fullscreen': fullscreen},
      );

  /// 是否全屏
  static Future<bool> isFullscreen() async =>
      await _channel.invokeMethod<bool>('isFullscreen') ?? false;

  // ── 窗口状态 ──

  static Future<void> maximize() => _channel.invokeMethod<void>('maximize');

  static Future<void> minimize() => _channel.invokeMethod<void>('minimize');

  static Future<void> restore() => _channel.invokeMethod<void>('restore');

  /// 显示 / 隐藏窗口
  ///
  /// 显示时若窗口处于最小化状态会自动还原。
  static Future<void> setVisible(bool visible) => _channel.invokeMethod<void>(
        'setVisible',
        <String, Object?>{'visible': visible},
      );

  static Future<bool> isVisible() async =>
      await _channel.invokeMethod<bool>('isVisible') ?? false;

  static Future<bool> isMaximized() async =>
      await _channel.invokeMethod<bool>('isMaximized') ?? false;

  static Future<bool> isMinimized() async =>
      await _channel.invokeMethod<bool>('isMinimized') ?? false;

  /// 设置最小尺寸，0 表示不限制
  static Future<void> setMinSize(int width, int height) =>
      _channel.invokeMethod<void>(
        'setMinSize',
        <String, Object?>{'width': width, 'height': height},
      );

  /// 设置最大尺寸，0 表示不限制
  static Future<void> setMaxSize(int width, int height) =>
      _channel.invokeMethod<void>(
        'setMaxSize',
        <String, Object?>{'width': width, 'height': height},
      );

  // ── 透明度 ──

  /// 设置窗口不透明度，0 = 全透明，255 = 不透明
  static Future<void> setOpacity(int opacity) => _channel.invokeMethod<void>(
        'setOpacity',
        <String, Object?>{'opacity': opacity},
      );

  /// 获取窗口不透明度
  static Future<int> getOpacity() async =>
      await _channel.invokeMethod<int>('getOpacity') ?? 255;
}
