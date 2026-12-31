import 'dart:async';
import 'dart:io';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:windows_plus/windows_plus.dart';

import '../common.dart';

/// 系统托盘演示：创建销毁、显示隐藏、图标与提示、菜单与事件
class TrayPage extends StatefulWidget {
  const TrayPage({super.key});

  @override
  State<TrayPage> createState() => _TrayPageState();
}

class _TrayPageState extends State<TrayPage> with DemoLogMixin {
  final TextEditingController _tip =
      TextEditingController(text: 'windows_plus 演示');
  StreamSubscription<TrayEvent>? _subscription;
  bool _created = false;
  bool _visible = false;
  bool _topMost = false;
  String _theme = 'light';

  @override
  void initState() {
    super.initState();
    _subscription = TrayController.events.listen(
      _onEvent,
      onError: (Object error) => log('托盘事件流错误 ✗ $error'),
    );
  }

  @override
  void dispose() {
    _subscription?.cancel();
    _tip.dispose();
    super.dispose();
  }

  Future<Uint8List> _iconBytes() async {
    final ByteData data = await rootBundle.load('assets/icon.ico');
    return data.buffer.asUint8List(data.offsetInBytes, data.lengthInBytes);
  }

  List<TrayMenuItem> _menuItems() => <TrayMenuItem>[
        const TrayMenuItem(id: 'show_window', text: '显示主窗口', bold: true),
        const TrayMenuItem.separator(),
        TrayMenuItem(id: 'toggle_top', text: '窗口置顶', checked: _topMost),
        TrayMenuItem(
          id: 'theme',
          text: '主题',
          children: <TrayMenuItem>[
            TrayMenuItem(
              id: 'theme_light',
              text: '浅色',
              radioCheck: true,
              checked: _theme == 'light',
            ),
            TrayMenuItem(
              id: 'theme_dark',
              text: '深色',
              radioCheck: true,
              checked: _theme == 'dark',
            ),
          ],
        ),
        const TrayMenuItem(id: 'about', text: '关于'),
        const TrayMenuItem(id: 'disabled_item', text: '禁用项', disabled: true),
        const TrayMenuItem.separator(),
        const TrayMenuItem(id: 'exit', text: '退出'),
      ];

  Future<void> _refreshMenu() async {
    if (!_created) {
      return;
    }
    await TrayController.setMenuItems(_menuItems());
    log('菜单已刷新（置顶=$_topMost，主题=$_theme）');
  }

  Future<void> _onEvent(TrayEvent event) async {
    log('托盘事件 → $event');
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
        await _handleMenuItem(event.itemId ?? '');
        break;
    }
  }

  Future<void> _handleMenuItem(String id) async {
    switch (id) {
      case 'show_window':
        await WindowController.setVisible(true);
        await WindowController.toForeground();
        break;
      case 'toggle_top':
        _topMost = !_topMost;
        await WindowController.setTopMost(_topMost);
        await _refreshMenu();
        break;
      case 'theme_light':
      case 'theme_dark':
        _theme = id == 'theme_light' ? 'light' : 'dark';
        await _refreshMenu();
        break;
      case 'about':
        log('windows_plus 系统托盘演示');
        break;
      case 'exit':
        log('从托盘退出应用');
        await TrayController.destroy();
        await WindowController.close();
        exit(0);
    }
  }

  Future<void> _create() async {
    try {
      await TrayController.create(
        bytes: await _iconBytes(),
        tip: _tip.text,
        show: true,
      );
      await TrayController.setMenuItems(_menuItems());
      if (!mounted) {
        return;
      }
      setState(() {
        _created = true;
        _visible = true;
      });
      log('托盘已创建（含菜单）');
    } catch (error) {
      log('创建托盘失败 ✗ $error');
    }
  }

  Future<void> _destroy() async {
    try {
      await TrayController.destroy();
      if (!mounted) {
        return;
      }
      setState(() {
        _created = false;
        _visible = false;
      });
      log('托盘已销毁');
    } catch (error) {
      log('销毁托盘失败 ✗ $error');
    }
  }

  Future<void> _run(String label, Future<void> Function() action) async {
    try {
      await action();
      log('$label ✓');
    } catch (error) {
      log('$label ✗ $error');
    }
  }

  Future<void> _queryVisible() async {
    try {
      final bool visible = await TrayController.isVisible();
      if (!mounted) {
        return;
      }
      setState(() => _visible = visible);
      log('isVisible() → $visible');
    } catch (error) {
      log('isVisible() ✗ $error');
    }
  }

  @override
  Widget build(BuildContext context) {
    return DemoPage(
      logLines: logs,
      onClearLog: clearLogs,
      children: <Widget>[
        DemoSection(
          title: '托盘图标',
          subtitle: '进程内单例，创建后需先销毁才能再次创建',
          children: <Widget>[
            DemoAction(
              label: '创建托盘',
              icon: Icons.add_circle_outline,
              onPressed: _created ? null : _create,
            ),
            DemoAction(
              label: '销毁托盘',
              icon: Icons.delete_outline,
              onPressed: _created ? _destroy : null,
            ),
            DemoAction(
              label: '显示',
              onPressed:
                  _created ? () => _run('show()', TrayController.show) : null,
            ),
            DemoAction(
              label: '隐藏',
              onPressed:
                  _created ? () => _run('hide()', TrayController.hide) : null,
            ),
            DemoAction(
              label: '是否可见',
              onPressed: _created ? _queryVisible : null,
            ),
            Text(
              _created ? (_visible ? '状态：可见' : '状态：已隐藏') : '状态：未创建',
              style: const TextStyle(fontSize: 12, color: Colors.black54),
            ),
          ],
        ),
        DemoSection(
          title: '提示文字与图标',
          subtitle: 'setTip / setIcon',
          children: <Widget>[
            SizedBox(
              width: 220,
              height: 34,
              child: TextField(
                controller: _tip,
                style: const TextStyle(fontSize: 12),
                decoration: const InputDecoration(
                  isDense: true,
                  hintText: '鼠标悬停提示',
                  contentPadding:
                      EdgeInsets.symmetric(horizontal: 8, vertical: 9),
                  border: OutlineInputBorder(),
                ),
              ),
            ),
            DemoAction(
              label: '应用提示',
              onPressed: _created
                  ? () => _run(
                        'setTip(${_tip.text})',
                        () => TrayController.setTip(_tip.text),
                      )
                  : null,
            ),
            DemoAction(
              label: '换成图标',
              onPressed: _created
                  ? () => _run('setIcon(bytes)', () async {
                        await TrayController.setIcon(bytes: await _iconBytes());
                      })
                  : null,
            ),
            DemoAction(
              label: '恢复默认图标',
              onPressed: _created
                  ? () => _run(
                        'setIcon(默认)',
                        () => TrayController.setIcon(),
                      )
                  : null,
            ),
          ],
        ),
        DemoSection(
          title: '右键菜单',
          subtitle: '普通项 / 加粗 / 勾选 / 单选 / 子菜单 / 禁用 / 分隔线 / 新列',
          children: <Widget>[
            DemoAction(
              label: '刷新菜单',
              onPressed: _created ? _refreshMenu : null,
            ),
            DemoAction(
              label: '主动弹出菜单',
              onPressed: _created
                  ? () => _run(
                        'showContextMenu()',
                        TrayController.showContextMenu,
                      )
                  : null,
            ),
            DemoAction(
              label: '清空菜单',
              onPressed: _created
                  ? () => _run('setMenuItems([])', () async {
                        await TrayController.setMenuItems(
                            const <TrayMenuItem>[]);
                      })
                  : null,
            ),
          ],
        ),
        const DemoSection(
          title: '交互说明',
          children: <Widget>[
            Text(
              '左键单击/双击会唤出主窗口；右键会弹出上面的菜单；'
              '点击“窗口置顶”会同步菜单勾选状态；点击“退出”销毁托盘并关闭应用。',
              style: TextStyle(fontSize: 12, color: Colors.black54),
            ),
          ],
        ),
      ],
    );
  }
}
