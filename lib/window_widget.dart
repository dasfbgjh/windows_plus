import 'dart:async';
import 'dart:io';
import 'dart:math' as math;

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:windows_plus/windows_plus.dart';

class WindowWidget extends StatefulWidget {
  final Widget? child;
  final String title;
  final String? subTitle;
  final Widget? icon;
  final int? x;
  final int? y;
  final int width;
  final int height;
  final int cornerRadius;
  final bool topMost;
  final bool showInTaskbar;
  final bool center;
  final bool transparentBackground;
  final int? minWidth;
  final int? minHeight;
  final int? maxWidth;
  final int? maxHeight;
  final double titleBarHeight;
  final double resizeEdgeThickness;
  final double resizeCornerSize;
  final WindowStyle style;

  final Function(bool maximized, Size windowSize, Offset windowPosition)?
      onStateChange;

  const WindowWidget({
    super.key,
    this.child,
    this.title = '',
    this.icon,
    this.subTitle,
    this.x,
    this.y,
    this.width = 750,
    this.height = 450,
    this.cornerRadius = 6,
    this.topMost = false,
    this.showInTaskbar = true,
    this.center = true,
    this.transparentBackground = false,
    this.minWidth,
    this.minHeight,
    this.maxWidth,
    this.maxHeight,
    this.titleBarHeight = 44,
    this.resizeEdgeThickness = 6,
    this.resizeCornerSize = 14,
    this.style = const WindowStyle(),
    this.onStateChange,
  });

  @override
  State<WindowWidget> createState() => _WindowWidgetState();
}

/// 窗口外观样式
///
/// 把窗口背景、边框、标题栏文字与控制按钮的视觉参数集中到一处，
/// 通过 [WindowWidget.style] 从外部传入。颜色与文字样式字段为空时
/// 取自当前 [Theme]，只覆盖需要调整的字段即可保持其余外观不变。
class WindowStyle {
  const WindowStyle({
    this.backgroundColor,
    this.borderColor,
    this.borderWidth = 1,
    this.titleBarPadding = const EdgeInsets.only(left: 14),
    this.iconBoxSize = 22,
    this.iconSize = 20,
    this.iconColor,
    this.iconTitleSpacing = 10,
    this.titleTextStyle,
    this.titleSubTitleSpacing = 12,
    this.subTitleTextStyle,
    this.buttonSize = const Size(44, 32),
    this.buttonMargin = const EdgeInsets.symmetric(horizontal: 2, vertical: 6),
    this.buttonBorderRadius = 6,
    this.buttonIconSize = 16,
    this.buttonIconColor,
    this.buttonHoverColor,
    this.closeButtonIconColor,
    this.closeButtonHoverColor,
    this.buttonAnimationDuration = const Duration(milliseconds: 120),
    this.tooltipWaitDuration = const Duration(milliseconds: 600),
    this.trailingSpacing = 4,
  });

  /// 窗口内容区背景色，为空时取 [ColorScheme.surface]
  final Color? backgroundColor;

  /// 窗口边框颜色，为空时取 [ColorScheme.outlineVariant]
  final Color? borderColor;

  /// 窗口边框宽度
  final double borderWidth;

  /// 标题栏左侧内容的内边距
  final EdgeInsets titleBarPadding;

  /// 标题图标占位区域尺寸
  final double iconBoxSize;

  /// 默认标题图标尺寸
  final double iconSize;

  /// 默认标题图标颜色，为空时取 [ColorScheme.primary]
  final Color? iconColor;

  /// 图标与标题之间的间距
  final double iconTitleSpacing;

  /// 标题文字样式，为空时取 [TextTheme.titleSmall]
  final TextStyle? titleTextStyle;

  /// 标题与副标题之间的间距
  final double titleSubTitleSpacing;

  /// 副标题文字样式，为空时取 [TextTheme.bodySmall]
  final TextStyle? subTitleTextStyle;

  /// 控制按钮尺寸
  final Size buttonSize;

  /// 控制按钮外边距
  final EdgeInsets buttonMargin;

  /// 控制按钮圆角
  final double buttonBorderRadius;

  /// 控制按钮图标尺寸
  final double buttonIconSize;

  /// 控制按钮图标颜色，为空时取 [ColorScheme.onSurface]
  final Color? buttonIconColor;

  /// 控制按钮悬停背景色，为空时取 [ColorScheme.onSurface] 的 8% 透明色
  final Color? buttonHoverColor;

  /// 关闭按钮悬停时的图标颜色，为空时取 [ColorScheme.onError]
  final Color? closeButtonIconColor;

  /// 关闭按钮悬停背景色，为空时取 [ColorScheme.error]
  final Color? closeButtonHoverColor;

  /// 控制按钮悬停动画时长
  final Duration buttonAnimationDuration;

  /// 控制按钮提示气泡的显示延迟
  final Duration tooltipWaitDuration;

  /// 控制按钮组右侧留白
  final double trailingSpacing;
}

class _WindowWidgetState extends State<WindowWidget> {
  bool _maximized = false;

  late final Drag _drag = Drag(
    interval: const Duration(milliseconds: 60),
    minWidth: (widget.minWidth ?? widget.resizeEdgeThickness).toDouble(),
    minHeight: (widget.minHeight ?? widget.resizeEdgeThickness).toDouble(),
    onEnd: _syncWindowState,
    onError: _reportError,
  );

  @override
  void initState() {
    super.initState();
    _configureWindow();
  }

  Future<void> _configureWindow() async {
    try {
      await WindowController.setBorderRadius(widget.cornerRadius);
      await WindowController.setSize(widget.width, widget.height);
      await WindowController.setNoBorder(true);
      if (widget.center) {
        await WindowController.center();
      } else if (widget.x != null && widget.y != null) {
        await WindowController.setPosition(widget.x!, widget.y!);
      }

      await WindowController.setTransparentBackground(
          widget.transparentBackground);

      await WindowController.setShowInTaskbar(widget.showInTaskbar);
      await WindowController.setTopMost(widget.topMost);
      await WindowController.setTitle(widget.title);

      if (widget.minWidth != null && widget.minHeight != null) {
        await WindowController.setMinSize(
            widget.minWidth!.round(), widget.minHeight!.round());
      }
      if (widget.maxWidth != null && widget.maxHeight != null) {
        await WindowController.setMaxSize(
            widget.maxWidth!.round(), widget.maxHeight!.round());
      }
    } catch (error) {
      _reportError(error);
    }
    await _syncWindowState();
  }

  Future<void> _syncWindowState() async {
    try {
      final bool maximized = await WindowController.isMaximized();
      final Size size = await WindowController.getSize();
      final Offset position = await WindowController.getPosition();
      if (!mounted) {
        return;
      }
      _maximized = maximized;
      if (widget.onStateChange != null) {
        widget.onStateChange!(maximized, size, position);
      }
    } catch (error) {
      _reportError(error);
    }
  }

  void _reportError(Object error) {
    final String message;
    if (error is MissingPluginException) {
      message = '当前平台未实现 windows_plus 原生侧';
    } else if (error is PlatformException) {
      message = error.message ?? error.code;
    } else if (error is ArgumentError) {
      message = error.message.toString();
    } else {
      message = error.toString();
    }
    if (!mounted) {
      return;
    }
    debugPrint(message);
  }

  Future<void> _beginDrag() async {
    if (_maximized) {
      return;
    }
    await _drag.start(DragType.move);
  }

  Future<void> _beginResize(DragType edge) async {
    if (_maximized) {
      return;
    }
    await _drag.start(edge);
  }

  void _updateDrag() => _drag.update();

  Future<void> _endDrag() => _drag.end();

  Future<void> _toggleMaximize() async {
    try {
      if (_maximized) {
        await WindowController.restore();
      } else {
        await WindowController.maximize();
      }
      await _syncWindowState();
    } catch (error) {
      _reportError(error);
    }
  }

  Future<void> _minimize() async {
    try {
      await WindowController.minimize();
    } catch (error) {
      _reportError(error);
    }
  }

  Future<void> _close() async {
    try {
      await WindowController.close();
    } catch (error) {
      _reportError(error);
    }
    exit(0);
  }

  @override
  void dispose() {
    _drag.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final WindowStyle style = widget.style;
    final ColorScheme scheme = Theme.of(context).colorScheme;
    final Color backgroundColor = style.backgroundColor ?? scheme.surface;
    final Color borderColor = style.borderColor ?? scheme.outlineVariant;
    final double radius = _maximized ? 0 : widget.cornerRadius.toDouble();
    return Scaffold(
      backgroundColor: Colors.transparent,
      body: Stack(
        children: <Widget>[
          Positioned.fill(
            child: ClipRRect(
              borderRadius: BorderRadius.circular(radius),
              child: DecoratedBox(
                decoration: BoxDecoration(
                  color: backgroundColor,
                  borderRadius: BorderRadius.circular(radius),
                  border: Border.all(
                    color: borderColor,
                    width: style.borderWidth,
                  ),
                ),
                child: Column(
                  children: <Widget>[
                    _buildTitleBar(context),
                    Expanded(child: widget.child ?? Container()),
                  ],
                ),
              ),
            ),
          ),
          ..._buildResizeHandles(),
        ],
      ),
    );
  }

  Widget _buildTitleBar(BuildContext context) {
    final WindowStyle style = widget.style;
    final ColorScheme scheme = Theme.of(context).colorScheme;
    final TextTheme textTheme = Theme.of(context).textTheme;
    final TextStyle titleTextStyle = style.titleTextStyle ??
        (textTheme.titleSmall ?? const TextStyle(fontSize: 13)).copyWith(
          fontWeight: FontWeight.w600,
          color: scheme.onSurface,
        );
    final TextStyle subTitleTextStyle = style.subTitleTextStyle ??
        (textTheme.bodySmall ?? const TextStyle(fontSize: 11)).copyWith(
          color: scheme.onSurfaceVariant,
        );
    final Color iconColor = style.iconColor ?? scheme.primary;
    return SizedBox(
      height: widget.titleBarHeight,
      child: Row(
        children: <Widget>[
          Expanded(
            child: GestureDetector(
              behavior: HitTestBehavior.opaque,
              onPanStart: (DragStartDetails details) => _beginDrag(),
              onPanUpdate: (DragUpdateDetails details) => _updateDrag(),
              onPanEnd: (DragEndDetails details) => _endDrag(),
              onPanCancel: _endDrag,
              onDoubleTap: _toggleMaximize,
              child: Padding(
                padding: style.titleBarPadding,
                child: Row(
                  children: <Widget>[
                    SizedBox(
                      width: style.iconBoxSize,
                      height: style.iconBoxSize,
                      child: widget.icon ??
                          Icon(
                            Icons.widgets_outlined,
                            size: style.iconSize,
                            color: iconColor,
                          ),
                    ),
                    SizedBox(width: style.iconTitleSpacing),
                    Text(
                      widget.title,
                      style: titleTextStyle,
                    ),
                    SizedBox(width: style.titleSubTitleSpacing),
                    if (widget.subTitle != null)
                      Flexible(
                        child: Text(
                          widget.subTitle!,
                          overflow: TextOverflow.ellipsis,
                          style: subTitleTextStyle,
                        ),
                      ),
                  ],
                ),
              ),
            ),
          ),
          _WindowButton(
            icon: Icons.remove_rounded,
            tooltip: '最小化',
            onTap: _minimize,
            style: style,
          ),
          _WindowButton(
            icon: _maximized
                ? Icons.filter_none_rounded
                : Icons.crop_square_rounded,
            tooltip: _maximized ? '还原' : '最大化',
            onTap: _toggleMaximize,
            style: style,
          ),
          _WindowButton(
            icon: Icons.close_rounded,
            tooltip: '关闭',
            onTap: _close,
            isClose: true,
            style: style,
          ),
          SizedBox(width: style.trailingSpacing),
        ],
      ),
    );
  }

  List<Widget> _buildResizeHandles() {
    if (_maximized) {
      return const <Widget>[];
    }

    return <Widget>[
      Positioned(
        left: 0,
        right: 0,
        top: 0,
        height: widget.resizeEdgeThickness,
        child: _ResizeHandle(
          edge: DragType.resizeTop,
          onStart: _beginResize,
          onUpdate: _updateDrag,
          onEnd: _endDrag,
        ),
      ),
      Positioned(
        left: 0,
        right: 0,
        bottom: 0,
        height: widget.resizeEdgeThickness,
        child: _ResizeHandle(
          edge: DragType.resizeBottom,
          onStart: _beginResize,
          onUpdate: _updateDrag,
          onEnd: _endDrag,
        ),
      ),
      Positioned(
        left: 0,
        top: 0,
        bottom: 0,
        width: widget.resizeEdgeThickness,
        child: _ResizeHandle(
          edge: DragType.resizeLeft,
          onStart: _beginResize,
          onUpdate: _updateDrag,
          onEnd: _endDrag,
        ),
      ),
      Positioned(
        right: 0,
        top: 0,
        bottom: 0,
        width: widget.resizeEdgeThickness,
        child: _ResizeHandle(
          edge: DragType.resizeRight,
          onStart: _beginResize,
          onUpdate: _updateDrag,
          onEnd: _endDrag,
        ),
      ),
      Positioned(
        left: 0,
        top: 0,
        width: widget.resizeCornerSize,
        height: widget.resizeCornerSize,
        child: _ResizeHandle(
          edge: DragType.resizeLeftTop,
          onStart: _beginResize,
          onUpdate: _updateDrag,
          onEnd: _endDrag,
        ),
      ),
      Positioned(
        right: 0,
        top: 0,
        width: widget.resizeCornerSize,
        height: widget.resizeCornerSize,
        child: _ResizeHandle(
          edge: DragType.resizeRightTop,
          onStart: _beginResize,
          onUpdate: _updateDrag,
          onEnd: _endDrag,
        ),
      ),
      Positioned(
        left: 0,
        bottom: 0,
        width: widget.resizeCornerSize,
        height: widget.resizeCornerSize,
        child: _ResizeHandle(
          edge: DragType.resizeLeftBottom,
          onStart: _beginResize,
          onUpdate: _updateDrag,
          onEnd: _endDrag,
        ),
      ),
      Positioned(
        right: 0,
        bottom: 0,
        width: widget.resizeCornerSize,
        height: widget.resizeCornerSize,
        child: _ResizeHandle(
          edge: DragType.resizeRightBottom,
          onStart: _beginResize,
          onUpdate: _updateDrag,
          onEnd: _endDrag,
        ),
      ),
    ];
  }
}

class _ResizeHandle extends StatelessWidget {
  const _ResizeHandle({
    required this.edge,
    required this.onStart,
    required this.onUpdate,
    required this.onEnd,
  });

  final DragType edge;
  final void Function(DragType edge) onStart;
  final VoidCallback onUpdate;
  final VoidCallback onEnd;

  @override
  Widget build(BuildContext context) {
    return MouseRegion(
      cursor: edge.cursor,
      child: GestureDetector(
        behavior: HitTestBehavior.opaque,
        onPanStart: (DragStartDetails details) => onStart(edge),
        onPanUpdate: (DragUpdateDetails details) => onUpdate(),
        onPanEnd: (DragEndDetails details) => onEnd(),
        onPanCancel: onEnd,
      ),
    );
  }
}

class _WindowButton extends StatefulWidget {
  const _WindowButton({
    required this.icon,
    required this.tooltip,
    required this.onTap,
    required this.style,
    this.isClose = false,
  });

  final IconData icon;
  final String tooltip;
  final VoidCallback onTap;
  final WindowStyle style;
  final bool isClose;

  @override
  State<_WindowButton> createState() => _WindowButtonState();
}

class _WindowButtonState extends State<_WindowButton> {
  bool _hovered = false;

  @override
  Widget build(BuildContext context) {
    final WindowStyle style = widget.style;
    final ColorScheme scheme = Theme.of(context).colorScheme;
    final Color hoverColor = widget.isClose
        ? (style.closeButtonHoverColor ?? scheme.error)
        : (style.buttonHoverColor ?? scheme.onSurface.withOpacity(0.08));
    final Color iconColor = _hovered && widget.isClose
        ? (style.closeButtonIconColor ?? scheme.onError)
        : (style.buttonIconColor ?? scheme.onSurface);
    return Tooltip(
      message: widget.tooltip,
      waitDuration: style.tooltipWaitDuration,
      child: MouseRegion(
        cursor: SystemMouseCursors.click,
        onEnter: (PointerEnterEvent event) => setState(() => _hovered = true),
        onExit: (PointerExitEvent event) => setState(() => _hovered = false),
        child: GestureDetector(
          behavior: HitTestBehavior.opaque,
          onTap: widget.onTap,
          child: AnimatedContainer(
            duration: style.buttonAnimationDuration,
            width: style.buttonSize.width,
            height: style.buttonSize.height,
            margin: style.buttonMargin,
            alignment: Alignment.center,
            decoration: BoxDecoration(
              color: _hovered ? hoverColor : Colors.transparent,
              borderRadius: BorderRadius.circular(style.buttonBorderRadius),
            ),
            child: Icon(
              widget.icon,
              size: style.buttonIconSize,
              color: iconColor,
            ),
          ),
        ),
      ),
    );
  }
}

enum DragType {
  none,
  move,
  resizeLeft,
  resizeRight,
  resizeTop,
  resizeBottom,
  resizeLeftTop,
  resizeRightTop,
  resizeLeftBottom,
  resizeRightBottom;

  bool get movesTop =>
      this == DragType.resizeTop ||
      this == DragType.resizeLeftTop ||
      this == DragType.resizeRightTop;

  bool get movesRight =>
      this == DragType.resizeRight ||
      this == DragType.resizeRightTop ||
      this == DragType.resizeRightBottom;

  bool get movesBottom =>
      this == DragType.resizeBottom ||
      this == DragType.resizeLeftBottom ||
      this == DragType.resizeRightBottom;

  bool get movesLeft =>
      this == DragType.resizeLeft ||
      this == DragType.resizeLeftTop ||
      this == DragType.resizeLeftBottom;

  MouseCursor get cursor {
    if (movesTop && movesLeft || movesBottom && movesRight) {
      return SystemMouseCursors.resizeUpLeftDownRight;
    }
    if (movesTop && movesRight || movesBottom && movesLeft) {
      return SystemMouseCursors.resizeUpRightDownLeft;
    }
    if (movesLeft || movesRight) {
      return SystemMouseCursors.resizeLeftRight;
    }
    if (movesTop || movesBottom) {
      return SystemMouseCursors.resizeUpDown;
    }
    return SystemMouseCursors.basic;
  }
}

/// 窗口拖拽控制器（移动 + 调整大小）
///
/// 封装"按下 → 拖动 → 松开"的完整流程，负责：
/// * 以光标屏幕坐标为锚点计算目标几何：光标位置不受窗口自身移动影响，
///   避免"窗口跟着动 → 局部坐标又变化"的反馈回路造成来回抖动；
/// * 最小更新间隔节流：高频指针事件合并成一次平台调用；
/// * 串行化平台调用：同一时刻只允许一次平台调用在飞，避免异步结果乱序；
/// * 松手兜底：补发最后一次未发送的几何，保证落点与光标一致。
///
/// [DragType.move] 通过 `setPosition` 移动窗口；[DragType.resizeLeft] 等
/// 缩放类型通过 `setBounds` 同时调整位置与尺寸。
class Drag {
  Drag({
    required this.interval,
    required this.onEnd,
    required this.onError,
    this.minWidth = 0,
    this.minHeight = 0,
  });

  /// 两次平台调用之间的最小间隔
  final Duration interval;

  /// 缩放时允许的最小宽度（逻辑像素）
  final double minWidth;

  /// 缩放时允许的最小高度（逻辑像素）
  final double minHeight;

  /// 拖拽结束且最后一次几何落地后的回调，用于同步窗口状态
  final Future<void> Function() onEnd;

  /// 平台调用失败时的回调
  final void Function(Object error) onError;

  DragType _type = DragType.none;
  DragType _activeType = DragType.none;

  Offset _windowStart = Offset.zero;
  Size _sizeStart = Size.zero;
  Offset _cursorStart = Offset.zero;
  Rect _lastTarget = Rect.zero;

  bool _updatePending = false;
  Timer? _timer;
  Future<void>? _task;
  DateTime _lastSendAt = DateTime.fromMillisecondsSinceEpoch(0);

  /// 是否处于拖拽中
  bool get isActive => _type != DragType.none;

  /// 当前拖拽类型
  DragType get type => _type;

  bool get isResize => _type != DragType.none && _type != DragType.move;

  /// 开始拖拽
  ///
  /// [type] 为 [DragType.none] 或已有拖拽进行中时忽略。
  Future<void> start(DragType type) async {
    if (_type != DragType.none || type == DragType.none) {
      return;
    }
    try {
      final Offset position = await WindowController.getPosition();
      final Size size = await WindowController.getSize();
      final Offset cursor = await WindowController.getCursorPosition();
      _type = type;
      _activeType = type;
      _windowStart = position;
      _sizeStart = size;
      _cursorStart = cursor;
      _lastTarget =
          Rect.fromLTWH(position.dx, position.dy, size.width, size.height);
      _updatePending = false;
      _timer?.cancel();
      _timer = null;
      _task = null;
      _lastSendAt = DateTime.fromMillisecondsSinceEpoch(0);
    } catch (error) {
      onError(error);
    }
  }

  /// 指针移动，只记录待更新标记并按最小间隔调度
  void update() {
    if (_type == DragType.none) {
      return;
    }
    _updatePending = true;
    _schedule();
  }

  /// 结束拖拽，等待在飞的调用并补发最后一次位置
  Future<void> end() async {
    if (_type == DragType.none) {
      return;
    }
    _type = DragType.none;
    _timer?.cancel();
    _timer = null;
    final Future<void>? inFlight = _task;
    if (inFlight != null) {
      await inFlight;
    }
    if (_updatePending) {
      _updatePending = false;
      try {
        await _applyToCursor();
      } catch (error) {
        onError(error);
      }
    }
    _activeType = DragType.none;
    await onEnd();
  }

  /// 释放定时器，避免销毁后仍有回调触发平台调用
  void dispose() {
    _type = DragType.none;
    _activeType = DragType.none;
    _updatePending = false;
    _timer?.cancel();
    _timer = null;
    _task = null;
  }

  void _schedule() {
    if (_task != null) {
      return;
    }
    final Duration elapsed = DateTime.now().difference(_lastSendAt);
    final Duration remaining = interval - elapsed;
    if (remaining <= Duration.zero) {
      _timer?.cancel();
      _timer = null;
      _task = _run();
      return;
    }
    if (_timer != null) {
      return;
    }
    _timer = Timer(remaining, () {
      _timer = null;
      _task = _run();
    });
  }

  Future<void> _run() async {
    _lastSendAt = DateTime.now();
    _updatePending = false;
    try {
      await _applyToCursor();
    } catch (error) {
      onError(error);
    } finally {
      _task = null;
      if (_updatePending && _type != DragType.none) {
        _schedule();
      }
    }
  }

  Future<void> _applyToCursor() async {
    final DragType type = _activeType;
    if (type == DragType.none) {
      return;
    }
    final Offset cursor = await WindowController.getCursorPosition();
    final Offset delta = cursor - _cursorStart;

    double x = _windowStart.dx;
    double y = _windowStart.dy;
    double width = _sizeStart.width;
    double height = _sizeStart.height;

    if (type == DragType.move) {
      x += delta.dx;
      y += delta.dy;
    } else {
      // 拖左边时右边界固定，宽度变化量与位置偏移量联动；触底后位置也停止移动
      if (_type.movesLeft) {
        width = math.max(minWidth, _sizeStart.width - delta.dx);
        x = _windowStart.dx + _sizeStart.width - width;
      } else if (_type.movesRight) {
        width = math.max(minWidth, _sizeStart.width + delta.dx);
      }

      if (_type.movesTop) {
        height = math.max(minHeight, _sizeStart.height - delta.dy);
        y = _windowStart.dy + _sizeStart.height - height;
      } else if (_type.movesBottom) {
        height = math.max(minHeight, _sizeStart.height + delta.dy);
      }
    }

    final Rect target = Rect.fromLTWH(
      x.roundToDouble(),
      y.roundToDouble(),
      width.roundToDouble(),
      height.roundToDouble(),
    );
    if (target == _lastTarget) {
      return;
    }
    _lastTarget = target;
    if (type == DragType.move) {
      await WindowController.setPosition(
          target.left.round(), target.top.round());
    } else {
      await WindowController.setBounds(target);
    }
  }
}
