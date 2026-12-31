import 'dart:async';
import 'dart:io';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:windows_plus/windows_plus.dart';

import '../common.dart';

/// 窗口能力演示：查询、尺寸位置、状态、样式、圆角、裁剪区域、光标、图标等
class WindowPage extends StatefulWidget {
  const WindowPage({super.key});

  @override
  State<WindowPage> createState() => _WindowPageState();
}

class _WindowPageState extends State<WindowPage> with DemoLogMixin {
  final Map<String, String> _info = <String, String>{};
  Map<String, bool> _flags = <String, bool>{};
  double _opacity = 255;
  double _radius = 10;
  WindowCursor _cursor = WindowCursor.arrow;
  Timer? _clickThroughTimer;

  static const Map<String, String> _flagLabels = <String, String>{
    'noBorder': '无边框',
    'resizable': '可调整大小',
    'titleBar': '标题栏',
    'systemMenu': '系统菜单',
    'minButton': '最小化按钮',
    'maxButton': '最大化按钮',
    'closeButton': '关闭按钮可用',
    'clipChildren': '裁剪子窗口',
    'clipSiblings': '裁剪兄弟窗口',
    'transparentBackground': '透明背景',
    'showInTaskbar': '任务栏显示',
  };

  @override
  void initState() {
    super.initState();
    _refresh();
  }

  @override
  void dispose() {
    _clickThroughTimer?.cancel();
    super.dispose();
  }

  Future<void> _run(String label, Future<void> Function() action) async {
    try {
      await action();
      log('$label ✓');
    } catch (error) {
      log('$label ✗ $error');
    }
  }

  Future<void> _show(String label, Future<Object?> Function() query) async {
    try {
      final Object? value = await query();
      log('$label → $value');
    } catch (error) {
      log('$label ✗ $error');
    }
  }

  Future<void> _refresh() async {
    try {
      final Map<String, bool> flags = await WindowController.getStyleFlags();
      final int hwnd = await WindowController.getHwnd();
      final bool isChild = await WindowController.isChild();
      final double dpiScale = await WindowController.getDpiScale();
      final Rect desktop = await WindowController.getDesktopSize();
      final Rect workArea = await WindowController.getWorkAreaSize();
      final Size size = await WindowController.getSize();
      final Size clientSize = await WindowController.getClientSize();
      final Offset position = await WindowController.getPosition();
      final Offset cursorPosition = await WindowController.getCursorPosition();
      final String title = await WindowController.getTitle();
      final int opacity = await WindowController.getOpacity();
      final bool fullscreen = await WindowController.isFullscreen();
      final bool visible = await WindowController.isVisible();
      final bool maximized = await WindowController.isMaximized();
      final bool minimized = await WindowController.isMinimized();
      final bool clickThrough = await WindowController.isClickThrough();
      if (!mounted) {
        return;
      }
      setState(() {
        _flags = <String, bool>{
          ...flags,
          // 这三个状态不在 getStyleFlags 的返回里，单独保留
          'topMost': _flags['topMost'] ?? false,
          'fullscreen': fullscreen,
          'clickThrough': clickThrough,
        };
        _opacity = opacity.toDouble();
        _info
          ..clear()
          ..addAll(<String, String>{
            'HWND': '$hwnd',
            '子控件': '$isChild',
            'DPI 缩放': dpiScale.toStringAsFixed(2),
            '标题': title,
            '窗口尺寸': '${size.width.round()} × ${size.height.round()}',
            '客户区尺寸':
                '${clientSize.width.round()} × ${clientSize.height.round()}',
            '窗口位置': '${position.dx.round()}, ${position.dy.round()}',
            '光标位置':
                '${cursorPosition.dx.round()}, ${cursorPosition.dy.round()}',
            '桌面区域': '${desktop.left.round()}, ${desktop.top.round()} '
                '${desktop.width.round()} × ${desktop.height.round()}',
            '工作区': '${workArea.left.round()}, ${workArea.top.round()} '
                '${workArea.width.round()} × ${workArea.height.round()}',
            '不透明度': '$opacity',
            '全屏': '$fullscreen',
            '可见': '$visible',
            '最大化': '$maximized',
            '最小化': '$minimized',
            '鼠标穿透': '$clickThrough',
          });
      });
    } catch (error) {
      log('读取窗口信息失败 ✗ $error');
    }
  }

  Future<void> _setFlag(String key, bool value) async {
    setState(() => _flags[key] = value);
    await _run('$key = $value', () async {
      switch (key) {
        case 'noBorder':
          await WindowController.setNoBorder(value);
          break;
        case 'resizable':
          await WindowController.setResizable(value);
          break;
        case 'titleBar':
          await WindowController.setTitleBar(value);
          break;
        case 'systemMenu':
          await WindowController.setSystemMenu(value);
          break;
        case 'minButton':
          await WindowController.setMinButton(value);
          break;
        case 'maxButton':
          await WindowController.setMaxButton(value);
          break;
        case 'closeButton':
          await WindowController.setCloseButton(value);
          break;
        case 'clipChildren':
          await WindowController.setClipChildren(value);
          break;
        case 'clipSiblings':
          await WindowController.setClipSiblings(value);
          break;
        case 'transparentBackground':
          await WindowController.setTransparentBackground(value);
          break;
        case 'showInTaskbar':
          await WindowController.setShowInTaskbar(value);
          break;
      }
    });
    await _refresh();
  }

  /// 裁剪区域使用物理像素，这里把逻辑尺寸乘以 DPI 缩放再下发
  Future<Size> _physicalClientSize() async {
    final Size logical = await WindowController.getClientSize();
    final double scale = await WindowController.getDpiScale();
    return Size(logical.width * scale, logical.height * scale);
  }

  Future<void> _setRoundRectRegion() async {
    final Size size = await _physicalClientSize();
    await WindowController.setWindowRgn(WindowRegion.roundRect(
      x: 0,
      y: 0,
      w: size.width.round(),
      h: size.height.round(),
      rx: 48,
      ry: 48,
    ));
  }

  Future<void> _setEllipseRegion() async {
    final Size size = await _physicalClientSize();
    await WindowController.setWindowRgn(WindowRegion.ellipse(
      x: 0,
      y: 0,
      w: size.width.round(),
      h: size.height.round(),
    ));
  }

  Future<void> _setPolygonRegion() async {
    final Size size = await _physicalClientSize();
    final double w = size.width;
    final double h = size.height;
    await WindowController.setWindowRgn(WindowRegion.polygon(<Offset>[
      Offset(w / 2, 0),
      Offset(w, h / 2),
      Offset(w / 2, h),
      Offset(0, h / 2),
    ]));
  }

  Future<void> _setCombinedRegion() async {
    final Size size = await _physicalClientSize();
    final double w = size.width;
    final double h = size.height;
    // 整块矩形中间挖掉一个椭圆，形成“镂空”窗口
    await WindowController.setWindowRgn(
        WindowRegion.combine('diff', <WindowRegion>[
      WindowRegion.rect(x: 0, y: 0, w: w.round(), h: h.round()),
      WindowRegion.ellipse(
        x: (w / 2 - h / 4).round(),
        y: (h / 2 - h / 4).round(),
        w: (h / 2).round(),
        h: (h / 2).round(),
      ),
    ]));
  }

  Future<void> _setIconFromAsset({required bool small}) async {
    final ByteData data = await rootBundle.load('assets/icon.ico');
    await WindowController.setIconFromBytes(
      data.buffer.asUint8List(data.offsetInBytes, data.lengthInBytes),
      small: small,
    );
  }

  Future<void> _setIconFromTempFile() async {
    final ByteData data = await rootBundle.load('assets/icon.ico');
    final String? temp = await SystemController.getPath(SystemFolder.temp);
    if (temp == null) {
      throw StateError('无法获取临时目录');
    }
    final File file = File('$temp\\windows_plus_demo.ico');
    await file.writeAsBytes(
      data.buffer.asUint8List(data.offsetInBytes, data.lengthInBytes),
    );
    await WindowController.setIcon(file.path, small: false);
  }

  Future<void> _hideThenRestore() async {
    await WindowController.setVisible(false);
    log('窗口已隐藏，1 秒后自动恢复');
    await Future<void>.delayed(const Duration(milliseconds: 1000));
    await WindowController.setVisible(true);
    await WindowController.toForeground();
    await _refresh();
  }

  Future<void> _toggleClickThrough(bool enable) async {
    _clickThroughTimer?.cancel();
    await _run('setClickThrough($enable)', () async {
      await WindowController.setClickThrough(enable);
    });
    if (enable) {
      log('鼠标穿透已开启，5 秒后自动恢复');
      _clickThroughTimer = Timer(const Duration(seconds: 5), () async {
        await WindowController.setClickThrough(false);
        log('鼠标穿透已自动恢复');
        await _refresh();
      });
    }
    await _refresh();
  }

  @override
  Widget build(BuildContext context) {
    return DemoPage(
      logLines: logs,
      onClearLog: clearLogs,
      children: <Widget>[
        DemoSection(
          title: '窗口信息',
          subtitle: '坐标与尺寸均为逻辑像素',
          children: <Widget>[
            DemoAction(
              label: '刷新',
              icon: Icons.refresh,
              onPressed: _refresh,
            ),
            DemoAction(
              label: '光标位置',
              icon: Icons.mouse,
              onPressed: () => _show(
                'getCursorPosition()',
                () => WindowController.getCursorPosition(),
              ),
            ),
            DemoAction(
              label: '置顶一次',
              onPressed: () => _run(
                'bringToTop()',
                WindowController.bringToTop,
              ),
            ),
            DemoAction(
              label: '置底',
              onPressed: () => _run(
                'bringToBottom()',
                WindowController.bringToBottom,
              ),
            ),
            DemoAction(
              label: '激活到前台',
              onPressed: () => _run(
                'toForeground()',
                WindowController.toForeground,
              ),
            ),
          ],
        ),
        if (_info.isNotEmpty) DemoInfo(entries: _info),
        const SizedBox(height: 10),
        DemoSection(
          title: '标题与尺寸位置',
          subtitle:
              'setSize / setClientSize / setPosition / setBounds / setRect',
          children: <Widget>[
            DemoAction(
              label: '设置标题',
              onPressed: () => _run('setTitle()', () async {
                final String title = 'windows_plus 演示 ${DateTime.now().second}';
                await WindowController.setTitle(title);
                log('新标题：$title');
              }),
            ),
            DemoAction(
              label: '读取标题',
              onPressed: () => _show('getTitle()', WindowController.getTitle),
            ),
            DemoAction(
              label: 'setSize(900, 700)',
              onPressed: () => _run(
                'setSize(900, 700)',
                () => WindowController.setSize(900, 700),
              ),
            ),
            DemoAction(
              label: 'setClientSize(880, 660)',
              onPressed: () => _run(
                'setClientSize(880, 660)',
                () => WindowController.setClientSize(880, 660),
              ),
            ),
            DemoAction(
              label: 'setPosition(80, 80)',
              onPressed: () => _run(
                'setPosition(80, 80)',
                () => WindowController.setPosition(80, 80),
              ),
            ),
            DemoAction(
              label: 'setBounds',
              onPressed: () => _run(
                'setBounds(120, 120, 900, 700)',
                () => WindowController.setBounds(
                  const Rect.fromLTWH(120, 120, 900, 700),
                ),
              ),
            ),
            DemoAction(
              label: 'setRect',
              onPressed: () => _run(
                'setRect(60, 60, 860, 640)',
                () => WindowController.setRect(60, 60, 860, 640),
              ),
            ),
            DemoAction(
              label: '工作区居中',
              onPressed: () => _run('center()', WindowController.center),
            ),
            DemoAction(
              label: '最小尺寸 720×520',
              onPressed: () => _run(
                'setMinSize(720, 520)',
                () => WindowController.setMinSize(720, 520),
              ),
            ),
            DemoAction(
              label: '取消尺寸限制',
              onPressed: () => _run('setMaxSize(0, 0)', () async {
                await WindowController.setMinSize(0, 0);
                await WindowController.setMaxSize(0, 0);
              }),
            ),
          ],
        ),
        DemoSection(
          title: '窗口状态',
          subtitle: '最大化 / 最小化 / 还原 / 显示隐藏 / 全屏 / 置顶',
          children: <Widget>[
            DemoAction(
              label: '最大化',
              onPressed: () => _run('maximize()', WindowController.maximize),
            ),
            DemoAction(
              label: '最小化',
              onPressed: () => _run('minimize()', WindowController.minimize),
            ),
            DemoAction(
              label: '还原',
              onPressed: () => _run('restore()', WindowController.restore),
            ),
            DemoAction(
              label: '隐藏 1 秒',
              onPressed: () => _run('setVisible()', _hideThenRestore),
            ),
            DemoAction(
              label: '是否全屏',
              onPressed: () =>
                  _show('isFullscreen()', WindowController.isFullscreen),
            ),
            DemoSwitch(
              label: '始终置顶',
              value: _flags['topMost'] ?? false,
              onChanged: (bool value) async {
                setState(() => _flags['topMost'] = value);
                await _run(
                  'setTopMost($value)',
                  () => WindowController.setTopMost(value),
                );
              },
            ),
            DemoSwitch(
              label: '全屏',
              value: _flags['fullscreen'] ?? false,
              onChanged: (bool value) async {
                setState(() => _flags['fullscreen'] = value);
                await _run(
                  'setFullscreen($value)',
                  () => WindowController.setFullscreen(value),
                );
                await _refresh();
              },
            ),
          ],
        ),
        DemoSection(
          title: '不透明度',
          subtitle: '60 为半透明，255 为完全不透明',
          children: <Widget>[
            SizedBox(
              width: 260,
              child: Slider(
                min: 60,
                max: 255,
                divisions: 39,
                value: _opacity,
                label: _opacity.round().toString(),
                onChanged: (double value) => setState(() => _opacity = value),
                onChangeEnd: (double value) => _run(
                  'setOpacity(${value.round()})',
                  () => WindowController.setOpacity(value.round()),
                ),
              ),
            ),
            Text(
              _opacity.round().toString(),
              style: const TextStyle(fontSize: 12),
            ),
          ],
        ),
        DemoSection(
          title: '窗口样式开关',
          subtitle: '对应 getStyleFlags() 的全部字段',
          children: <Widget>[
            for (final String key in _flagLabels.keys)
              DemoSwitch(
                label: _flagLabels[key]!,
                value: _flags[key] ?? false,
                onChanged: (bool value) => _setFlag(key, value),
              ),
          ],
        ),
        DemoSection(
          title: '圆角与裁剪区域',
          subtitle: 'setBorderRadius / setWindowRgn',
          children: <Widget>[
            SizedBox(
              width: 220,
              child: Slider(
                min: 0,
                max: 30,
                divisions: 30,
                value: _radius,
                label: _radius.round().toString(),
                onChanged: (double value) => setState(() => _radius = value),
                onChangeEnd: (double value) => _run(
                  'setBorderRadius(${value.round()})',
                  () => WindowController.setBorderRadius(value.round()),
                ),
              ),
            ),
            DemoAction(
              label: '圆角矩形区域',
              onPressed: () => _run('roundRect 区域', _setRoundRectRegion),
            ),
            DemoAction(
              label: '椭圆区域',
              onPressed: () => _run('ellipse 区域', _setEllipseRegion),
            ),
            DemoAction(
              label: '菱形区域',
              onPressed: () => _run('polygon 区域', _setPolygonRegion),
            ),
            DemoAction(
              label: '镂空区域',
              onPressed: () => _run('combine(diff) 区域', _setCombinedRegion),
            ),
            DemoAction(
              label: '移除裁剪',
              onPressed: () => _run(
                'setWindowRgn(null)',
                () => WindowController.setWindowRgn(null),
              ),
            ),
          ],
        ),
        DemoSection(
          title: '光标与图标',
          subtitle: 'setCursor / setIcon / setIconFromBytes',
          children: <Widget>[
            Container(
              height: 32,
              padding: const EdgeInsets.symmetric(horizontal: 8),
              decoration: BoxDecoration(
                color: const Color(0xFFEFF1F5),
                borderRadius: BorderRadius.circular(6),
              ),
              child: DropdownButtonHideUnderline(
                child: DropdownButton<WindowCursor>(
                  value: _cursor,
                  isDense: true,
                  style: const TextStyle(fontSize: 12, color: Colors.black87),
                  items: WindowCursor.values
                      .map((WindowCursor cursor) =>
                          DropdownMenuItem<WindowCursor>(
                            value: cursor,
                            child: Text(cursor.name),
                          ))
                      .toList(),
                  onChanged: (WindowCursor? cursor) async {
                    if (cursor == null) {
                      return;
                    }
                    setState(() => _cursor = cursor);
                    await _run(
                      'setCursor(${cursor.name})',
                      () => WindowController.setCursor(cursor),
                    );
                  },
                ),
              ),
            ),
            DemoAction(
              label: '小图标（内存）',
              onPressed: () => _run('setIconFromBytes(small: true)',
                  () => _setIconFromAsset(small: true)),
            ),
            DemoAction(
              label: '大图标（内存）',
              onPressed: () => _run('setIconFromBytes(small: false)',
                  () => _setIconFromAsset(small: false)),
            ),
            DemoAction(
              label: '从临时文件加载',
              onPressed: () => _run('setIcon(path)', _setIconFromTempFile),
            ),
          ],
        ),
        DemoSection(
          title: '鼠标穿透',
          subtitle: '开启后 5 秒自动恢复，避免窗口无法再被点击',
          children: <Widget>[
            DemoSwitch(
              label: '鼠标穿透',
              value: _flags['clickThrough'] ?? false,
              onChanged: _toggleClickThrough,
            ),
            DemoAction(
              label: '查询状态',
              onPressed: () =>
                  _show('isClickThrough()', WindowController.isClickThrough),
            ),
          ],
        ),
      ],
    );
  }
}
