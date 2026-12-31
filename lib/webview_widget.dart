import 'dart:async';

import 'package:flutter/rendering.dart';
import 'package:flutter/services.dart';
import 'package:flutter/widgets.dart';

import 'webview_controller.dart';

/// 实例事件回调，只会收到当前控件所属实例的事件
typedef WebviewWidgetEventCallback = void Function(WebViewEvent event);

/// 创建或操作失败时回调
typedef WebviewWidgetErrorCallback = void Function(Object error);

/// 内嵌在 Flutter 布局中的 WebView2 控件
///
/// 控件本身不渲染任何像素，只负责在 Flutter 布局中占位，并把占位区域的位置与
/// 尺寸持续同步给原生侧的 WebView2 子窗口。因此控件必须放在有确定尺寸的位置，
/// 例如 [SizedBox]、[AspectRatio]、[Expanded] 内部；放在无界约束（如未指定高度的
/// [Column]）中会因占位区域无界而报错。
///
/// 控件不负责创建与销毁实例，实例由 [controller] 持有，生命周期由调用方管理：
///
/// ```dart
/// WebViewController? _controller;
///
/// Future<void> _open() async {
///   final WebViewController controller = await WebViewController.create(
///     config: WebViewConfig(initialUrl: 'https://flutter.dev'),
///   );
///   setState(() => _controller = controller);
/// }
///
/// Widget build(BuildContext context) {
///   final WebViewController? controller = _controller;
///   return SizedBox(
///     height: 220,
///     child: controller == null
///         ? const SizedBox.expand()
///         : WebviewWidget(controller: controller),
///   );
/// }
/// ```
///
/// 导航、脚本、消息收发等操作直接在 [controller] 上调用。
///
/// 由于 WebView2 是独立的原生子窗口，它始终位于 Flutter 内容之上：
/// 覆盖在它上方的 Flutter 弹窗、菜单会被遮挡，需要临时调用
/// [WebViewController.setVisible] 隐藏，或把 [visible] 置为 `false`。
///
/// 控件会自动处理"被父级裁掉"的场景：每帧把占位区域与整条祖先裁剪链
/// （滚动视口、`ClipRect`/`ClipRRect` 等）求交，只把可见部分同步给原生
/// 子窗口的窗口区域。因此放进 [SingleChildScrollView]、[ListView] 时，
/// 滚出可见范围的部分不会被绘制，也不会遮挡其它 Flutter 内容。
class WebviewWidget extends StatefulWidget {
  const WebviewWidget({
    super.key,
    required this.controller,
    this.visible = true,
    this.clipToVisibleArea = true,
    this.placeholder,
    this.onEvent,
    this.onError,
  });

  /// 控件绑定的控制器，决定显示哪个实例
  final WebViewController controller;

  /// 是否显示 WebView2 子窗口，变化时立即同步到原生侧
  final bool visible;

  /// 是否按控件在裁剪链中的可见区域裁剪原生子窗口
  ///
  /// 默认开启，避免原生子窗口溢出滚动区域。关闭后子窗口始终铺满占位区域，
  /// 需要自行处理遮挡问题。
  final bool clipToVisibleArea;

  /// 占位区域的内容，为空时使用透明占位块
  ///
  /// 占位内容只影响 Flutter 侧绘制，不会遮挡 WebView2 子窗口。
  final Widget? placeholder;

  /// 收到当前实例的事件
  final WebviewWidgetEventCallback? onEvent;

  /// 同步或显示失败
  final WebviewWidgetErrorCallback? onError;

  @override
  State<WebviewWidget> createState() => _WebviewWidgetState();
}

class _WebviewWidgetState extends State<WebviewWidget> {
  Rect? _appliedRect;
  Rect? _appliedClip;
  StreamSubscription<WebViewEvent>? _subscription;

  @override
  void initState() {
    super.initState();
    _subscription = WebViewController.events.listen(
      _handleEvent,
      onError: (Object error) {
        if (error is MissingPluginException) {
          return;
        }
        _reportError(error);
      },
    );
    // 原生实例创建后默认可见，这里必须立刻同步初始的 visible，
    // 否则 visible 为 false 的控件也会在屏幕上显示出来
    _applyVisible();
    _scheduleSync();
  }

  @override
  void didUpdateWidget(WebviewWidget oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.controller.id != widget.controller.id) {
      // 换绑到另一个实例时，下一次同步必须重新下发边界与裁剪区域
      _appliedRect = null;
      _appliedClip = null;
    }
    if (oldWidget.visible != widget.visible) {
      _applyVisible();
    }
  }

  @override
  void dispose() {
    _subscription?.cancel();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    return widget.placeholder ?? const SizedBox.expand();
  }

  /// 每帧结束后检查一次占位区域，覆盖布局变化、滚动、动画位移等场景
  void _scheduleSync() {
    WidgetsBinding.instance.addPostFrameCallback((Duration _) {
      if (!mounted) {
        return;
      }
      _syncBounds();
      _scheduleSync();
    });
  }

  void _syncBounds() {
    final Rect? rect = _currentRect();
    if (rect == null || rect.isEmpty) {
      return;
    }
    if (_appliedRect != rect) {
      _appliedRect = rect;
      widget.controller
          .setBounds(
            x: rect.left.round(),
            y: rect.top.round(),
            width: rect.width.round(),
            height: rect.height.round(),
          )
          .catchError(_reportError);
    }
    _syncClip(rect);
  }

  void _syncClip(Rect rect) {
    final Rect? clip = widget.clipToVisibleArea ? _visibleClip(rect) : null;
    if (_appliedClip == clip) {
      return;
    }
    _appliedClip = clip;
    widget.controller.setClipRect(clip).catchError(_reportError);
  }

  /// 计算需要下发给原生侧的裁剪区域（相对控件左上角）
  ///
  /// 返回 null 表示控件完全可见，原生子窗口保持完整尺寸。
  Rect? _visibleClip(Rect rect) {
    final Rect visible = _visibleRect(rect);
    if (visible.isEmpty) {
      // 完全滚出可见范围：下发空区域，原生窗口既不绘制也不响应鼠标
      return Rect.zero;
    }
    const double epsilon = 1.0;
    final bool fullyVisible = (visible.left - rect.left).abs() < epsilon &&
        (visible.top - rect.top).abs() < epsilon &&
        (visible.right - rect.right).abs() < epsilon &&
        (visible.bottom - rect.bottom).abs() < epsilon;
    if (fullyVisible) {
      return null;
    }
    return visible.shift(-rect.topLeft);
  }

  /// 把占位区域与祖先裁剪链逐层求交，得到屏幕上真正可见的部分
  Rect _visibleRect(Rect rect) {
    Rect visible = rect;
    RenderObject? node = context.findRenderObject();
    while (node != null) {
      final Object? parent = node.parent;
      if (parent is! RenderObject) {
        break;
      }
      node = parent;
      if (node is RenderBox &&
          node.attached &&
          node.hasSize &&
          _clipsChild(node)) {
        visible =
            visible.intersect(node.localToGlobal(Offset.zero) & node.size);
        if (visible.isEmpty) {
          return visible;
        }
      }
    }
    return visible;
  }

  /// 判断某个渲染对象是否会裁剪它的子树
  static bool _clipsChild(RenderObject node) {
    if (node is RenderView) {
      return true;
    }
    if (node is RenderViewport) {
      return node.clipBehavior != Clip.none;
    }
    if (node is RenderAbstractViewport) {
      return true;
    }
    if (node is RenderClipRect ||
        node is RenderClipRRect ||
        node is RenderClipOval ||
        node is RenderClipPath) {
      return true;
    }
    if (node is RenderStack) {
      return node.clipBehavior != Clip.none;
    }
    if (node is RenderFlex) {
      return node.clipBehavior != Clip.none;
    }
    return false;
  }

  Rect? _currentRect() {
    final RenderObject? object = context.findRenderObject();
    if (object is! RenderBox || !object.hasSize || !object.attached) {
      return null;
    }
    return object.localToGlobal(Offset.zero) & object.size;
  }

  void _applyVisible() {
    widget.controller.setVisible(widget.visible).catchError(_reportError);
  }

  void _handleEvent(WebViewEvent event) {
    if (event.id != widget.controller.id) {
      return;
    }
    widget.onEvent?.call(event);
  }

  void _reportError(Object error) {
    final WebviewWidgetErrorCallback? handler = widget.onError;
    if (handler != null) {
      handler(error);
      return;
    }
    FlutterError.reportError(
      FlutterErrorDetails(exception: error, library: 'windows_plus'),
    );
  }
}
