import 'dart:async';

import 'package:flutter/services.dart';

/// 托盘菜单项
///
/// [id] 用于在 [TrayController.events] 的 `menuItem` 事件中标识被点击的项，
/// 分隔符项无需设置。
class TrayMenuItem {
  const TrayMenuItem({
    this.id = '',
    this.text = '',
    this.separator = false,
    this.disabled = false,
    this.checked = false,
    this.bold = false,
    this.radioCheck = false,
    this.barBreak = false,
    this.children = const <TrayMenuItem>[],
  });

  /// 分隔线
  const TrayMenuItem.separator()
      : id = '',
        text = '',
        separator = true,
        disabled = false,
        checked = false,
        bold = false,
        radioCheck = false,
        barBreak = false,
        children = const <TrayMenuItem>[];

  /// 菜单项标识，点击后随事件回传
  final String id;

  /// 显示文本
  final String text;

  /// 是否为分隔线
  final bool separator;

  /// 是否禁用（置灰）
  final bool disabled;

  /// 是否显示勾选标记
  final bool checked;

  /// 是否作为默认项加粗显示
  final bool bold;

  /// 是否使用单选圆点样式
  final bool radioCheck;

  /// 是否在新列起始位置显示
  ///
  /// 对应 Win32 的 `MF_MENUBARBREAK`。多列布局不受系统菜单主题支持，
  /// 菜单一旦出现第二列就会整体退回经典绘制样式（直角、无圆角与阴影）。
  final bool barBreak;

  /// 子菜单项
  final List<TrayMenuItem> children;

  Map<String, Object?> toMap() => <String, Object?>{
        'id': id,
        'text': text,
        'separator': separator,
        'disabled': disabled,
        'checked': checked,
        'bold': bold,
        'radioCheck': radioCheck,
        'barBreak': barBreak,
        'children': children.map((TrayMenuItem item) => item.toMap()).toList(),
      };
}

/// 托盘事件类型
class TrayEventType {
  const TrayEventType._();

  /// 左键单击
  static const String click = 'click';

  /// 左键双击
  static const String doubleClick = 'doubleClick';

  /// 右键单击（未注册右键回调时原生侧会直接弹出菜单）
  static const String rightClick = 'rightClick';

  /// 菜单项被选中，[TrayEvent.itemId] 为对应项标识
  static const String menuItem = 'menuItem';
}

/// 托盘事件
class TrayEvent {
  const TrayEvent({required this.type, this.itemId});

  final String type;

  /// 仅 [TrayEventType.menuItem] 事件有值
  final String? itemId;

  static TrayEvent? tryParse(Object? raw) {
    if (raw is! Map) {
      return null;
    }
    final String? type = raw['type'] as String?;
    if (type == null) {
      return null;
    }
    return TrayEvent(type: type, itemId: raw['itemId'] as String?);
  }

  @override
  String toString() => 'TrayEvent($type${itemId == null ? '' : ':$itemId'})';
}

/// 系统托盘控制器
///
/// 托盘在进程内是单例：同一时间只能创建一个，销毁后才能再次创建。
/// 仅 Windows 平台可用，其他平台调用会抛 [MissingPluginException]。
class TrayController {
  const TrayController._();

  static const MethodChannel _channel = MethodChannel('widget_tray');
  static const EventChannel _eventChannel = EventChannel('widget_tray/events');

  static Stream<TrayEvent>? _sharedEvents;

  /// 托盘交互事件流
  ///
  /// 原生侧只维护一个事件接收端，因此这里复用同一条广播流，
  /// 避免后订阅者把先前的订阅挤出。
  static Stream<TrayEvent> get events => _sharedEvents ??= _eventChannel
      .receiveBroadcastStream()
      .map(TrayEvent.tryParse)
      .where((TrayEvent? event) => event != null)
      .cast<TrayEvent>();

  /// 创建托盘图标
  ///
  /// 图标支持两种来源：
  /// - [path]：图标文件路径（.ico），对应原生 `iconFromFile`
  /// - [bytes]：内存中的 .ico 数据（如 Flutter 资源），对应原生 `iconFromMemory`
  ///
  /// 两者都为空时使用系统默认图标；同时提供时以 [bytes] 优先。
  /// [width]、[height] 为 0 时使用图标自身尺寸。
  /// [tip] 为鼠标悬停时显示的提示文字。
  static Future<void> create({
    String? path,
    Uint8List? bytes,
    int width = 0,
    int height = 0,
    String tip = '',
    bool show = true,
  }) =>
      _channel.invokeMethod<void>('create', <String, Object?>{
        'path': path ?? '',
        'bytes': bytes,
        'width': width,
        'height': height,
        'tip': tip,
        'show': show,
      });

  /// 销毁托盘图标并释放其占用的资源
  static Future<void> destroy() => _channel.invokeMethod<void>('destroy');

  /// 在通知区域显示托盘图标
  static Future<void> show() => _channel.invokeMethod<void>('show');

  /// 从通知区域移除托盘图标
  static Future<void> hide() => _channel.invokeMethod<void>('hide');

  /// 托盘图标当前是否可见
  static Future<bool> isVisible() async =>
      await _channel.invokeMethod<bool>('isVisible') ?? false;

  /// 替换托盘图标，图标来源同 [create]；两者都为空时恢复系统默认图标
  static Future<void> setIcon({
    String? path,
    Uint8List? bytes,
    int width = 0,
    int height = 0,
  }) =>
      _channel.invokeMethod<void>('setIcon', <String, Object?>{
        'path': path ?? '',
        'bytes': bytes,
        'width': width,
        'height': height,
      });

  /// 设置鼠标悬停提示文字
  static Future<void> setTip(String tip) =>
      _channel.invokeMethod<void>('setTip', <String, Object?>{'tip': tip});

  /// 设置右键菜单项，传空列表则移除菜单
  static Future<void> setMenuItems(List<TrayMenuItem> items) =>
      _channel.invokeMethod<void>('setMenuItems', <String, Object?>{
        'items': items.map((TrayMenuItem item) => item.toMap()).toList(),
      });

  /// 主动弹出右键菜单（通常在 [TrayEventType.rightClick] 事件中调用）
  static Future<void> showContextMenu() =>
      _channel.invokeMethod<void>('showContextMenu');
}
