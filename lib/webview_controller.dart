import 'dart:async';
import 'dart:convert';

import 'package:flutter/services.dart';

/// WebView2 初始化配置
///
/// 对应原生侧 `WebViewConfig`，字段缺失时使用默认值。
class WebViewConfig {
  const WebViewConfig({
    this.browserPath,
    this.userDataDir,
    this.initialUrl,
    this.additionalBrowserArguments,
    this.disableWebSecurity = false,
    this.devToolsEnabled = true,
    this.consoleEnabled = true,
    this.statusBarEnabled = false,
    this.defaultContextMenusEnabled = true,
    this.zoomControlEnabled = false,
    this.scriptEnabled = true,
    this.webMessageEnabled = true,
    this.transparentBackground = false,
  });

  /// 内置 WebView2 Runtime 所在目录；为空则查找系统已安装的 Runtime
  final String? browserPath;

  /// 用户数据目录；为空则使用 exe 目录下的 `windows_plus_webview`
  final String? userDataDir;

  /// 创建完成后自动导航的地址
  final String? initialUrl;

  /// 额外的浏览器启动参数
  final String? additionalBrowserArguments;

  /// 是否关闭同源策略（追加 `--disable-web-security`）
  final bool disableWebSecurity;

  /// 是否允许打开开发者工具
  final bool devToolsEnabled;

  /// 是否拦截并转发页面 console 输出
  final bool consoleEnabled;

  /// 是否显示状态栏
  final bool statusBarEnabled;

  /// 是否允许默认右键菜单
  final bool defaultContextMenusEnabled;

  /// 是否允许 Ctrl+滚轮缩放
  final bool zoomControlEnabled;

  /// 是否允许页面执行脚本
  final bool scriptEnabled;

  /// 是否允许 `postMessage` 通信
  final bool webMessageEnabled;

  /// 是否使用透明背景
  final bool transparentBackground;

  Map<String, Object?> toMap() => <String, Object?>{
        'browserPath': browserPath,
        'userDataDir': userDataDir,
        'initialUrl': initialUrl,
        'additionalBrowserArguments': additionalBrowserArguments,
        'disableWebSecurity': disableWebSecurity,
        'devToolsEnabled': devToolsEnabled,
        'consoleEnabled': consoleEnabled,
        'statusBarEnabled': statusBarEnabled,
        'defaultContextMenusEnabled': defaultContextMenusEnabled,
        'zoomControlEnabled': zoomControlEnabled,
        'scriptEnabled': scriptEnabled,
        'webMessageEnabled': webMessageEnabled,
        'transparentBackground': transparentBackground,
      };
}

/// console 输出的级别，数值与 Chromium 的 `console` 方法顺序一致
enum WebViewConsoleLevel {
  debug(0),
  log(1),
  info(2),
  warning(3),
  error(4);

  const WebViewConsoleLevel(this.value);

  final int value;

  static WebViewConsoleLevel fromValue(int value) {
    for (final WebViewConsoleLevel level in WebViewConsoleLevel.values) {
      if (level.value == value) {
        return level;
      }
    }
    return WebViewConsoleLevel.log;
  }
}

/// 一条 WebView 事件
///
/// 通过 [WebViewController.events] 订阅，[id] 对应创建时返回的实例 ID。
class WebViewEvent {
  const WebViewEvent({
    required this.id,
    required this.type,
    required this.payload,
  });

  /// 实例 ID
  final int id;

  /// 事件类型，取值见 [WebViewEventType]
  final String type;

  /// 事件附带的原始字段
  final Map<Object?, Object?> payload;

  static WebViewEvent? tryParse(Object? event) {
    if (event is! Map) {
      return null;
    }
    final Object? id = event['id'];
    final Object? type = event['type'];
    if (id is! int || type is! String) {
      return null;
    }
    return WebViewEvent(id: id, type: type, payload: event);
  }

  /// 导航开始时的目标地址
  String? get url => payload['url'] as String?;

  /// 导航是否成功（`navigationCompleted`）
  bool? get success => payload['success'] as bool?;

  /// 页面标题（`titleChanged`）
  String? get title => payload['title'] as String?;

  /// 页面发来的 JSON 文本（`webMessage`）
  String? get json => payload['json'] as String?;

  /// 消息是否来自子 frame（`webMessage`）
  bool get fromFrame => payload['fromFrame'] == true;

  /// 新窗口请求是否由用户触发（`newWindowRequested`）
  bool get userInitiated => payload['userInitiated'] == true;

  /// console 级别（`consoleMessage`）
  WebViewConsoleLevel get level {
    final Object? raw = payload['level'];
    return WebViewConsoleLevel.fromValue(raw is int ? raw : 1);
  }

  /// console 文本（`consoleMessage`）
  String? get message => payload['message'] as String?;

  @override
  String toString() => 'WebViewEvent(id: $id, type: $type)';
}

/// 事件类型常量，与原生侧 `EmitEvent` 的 type 字段一一对应
class WebViewEventType {
  const WebViewEventType._();

  static const String navigationStarting = 'navigationStarting';
  static const String navigationCompleted = 'navigationCompleted';
  static const String webMessage = 'webMessage';
  static const String consoleMessage = 'consoleMessage';
  static const String titleChanged = 'titleChanged';
  static const String windowCloseRequested = 'windowCloseRequested';
  static const String newWindowRequested = 'newWindowRequested';
  static const String webResourceRequested = 'webResourceRequested';
  static const String webResourceResponseReceived =
      'webResourceResponseReceived';
  static const String nativeCall = 'nativeCall';
}

/// Web 资源类型，取值与原生 `COREWEBVIEW2_WEB_RESOURCE_CONTEXT` 一致
enum WebResourceContext {
  all(0),
  document(1),
  stylesheet(2),
  image(3),
  media(4),
  font(5),
  script(6),
  xmlHttpRequest(7),
  fetch(8),
  textTrack(9),
  eventSource(10),
  webSocket(11),
  manifest(12),
  signedExchange(13),
  ping(14),
  cspViolationReport(15),
  other(16);

  const WebResourceContext(this.value);

  final int value;

  static WebResourceContext fromValue(int value) {
    for (final WebResourceContext context in WebResourceContext.values) {
      if (context.value == value) {
        return context;
      }
    }
    return WebResourceContext.all;
  }
}

/// 页面发起的一次原生调用，等待 Dart 侧回应
class WebViewNativeCall {
  WebViewNativeCall._({
    required this.controller,
    required this.callId,
    required this.name,
    required this.args,
  });

  /// 发起该调用的控制器
  final WebViewController controller;

  /// 调用 ID，回应时需要回传
  final String callId;

  /// JS 端调用的方法名
  final String name;

  /// JS 端传入的参数列表
  final List<Object?> args;

  /// 以成功值回应，页面侧的 Promise 会 resolve
  Future<bool> resolve([Object? result]) =>
      controller.resolveNativeCall(callId, result: result);

  /// 以失败原因回应，页面侧的 Promise 会 reject
  Future<bool> reject(String error) =>
      controller.resolveNativeCall(callId, error: error);

  @override
  String toString() => 'WebViewNativeCall($name#$callId)';
}

/// 一个被拦截并挂起的 Web 请求
///
/// 通过 [WebViewController.requests] 获取。请求在原生侧被 deferral 挂起，
/// 必须调用 [allow]、[respond] 或 [block] 之一才会继续，否则页面加载会一直
/// 停在该请求上。
class WebViewRequest {
  WebViewRequest._({
    required this.controller,
    required this.requestId,
    required this.url,
    required this.method,
    required this.headers,
    required this.body,
    required this.resourceContext,
  });

  /// 发起该请求的控制器
  final WebViewController controller;

  /// 原生侧分配的请求 ID，仅用于内部回应
  final int requestId;

  /// 请求地址
  final String url;

  /// 请求方法（GET / POST 等）
  final String method;

  /// 请求头
  final Map<String, String> headers;

  /// 请求体的原始字节
  ///
  /// 无请求体时为空
  final Uint8List body;

  /// 资源类型
  final WebResourceContext resourceContext;

  bool _resolved = false;

  /// 是否已经回应过该请求
  bool get isResolved => _resolved;

  /// 放行请求，交由 WebView2 正常发起网络请求
  Future<void> allow() => _resolve(allow: true);

  /// 拦截请求并返回指定内容
  Future<void> respond({
    int statusCode = 200,
    String reasonPhrase = 'OK',
    Map<String, String> headers = const <String, String>{
      'Content-Type': 'text/plain; charset=utf-8',
    },
    Uint8List? body,
  }) =>
      _resolve(
        allow: false,
        statusCode: statusCode,
        reasonPhrase: reasonPhrase,
        headers: headers,
        body: body,
      );

  /// 拒绝请求（默认 403 Forbidden）
  Future<void> block({
    int statusCode = 403,
    String reasonPhrase = 'Forbidden',
    Map<String, String> headers = const <String, String>{},
    Uint8List? body,
  }) =>
      _resolve(
        allow: false,
        statusCode: statusCode,
        reasonPhrase: reasonPhrase,
        headers: headers,
        body: body,
      );

  Future<void> _resolve({
    required bool allow,
    int statusCode = 200,
    String reasonPhrase = 'OK',
    Map<String, String> headers = const <String, String>{},
    Uint8List? body,
  }) async {
    if (_resolved) {
      return;
    }
    _resolved = true;
    await controller._resolveRequest(
      requestId: requestId,
      allow: allow,
      statusCode: statusCode,
      reasonPhrase: reasonPhrase,
      headers: headers,
      body: body,
    );
  }

  @override
  String toString() => 'WebViewRequest($method $url)';
}

/// 一条已收到的 Web 响应（只读观察，无法修改）
class WebViewResponse {
  const WebViewResponse({
    required this.url,
    required this.method,
    required this.statusCode,
    required this.reasonPhrase,
    required this.headers,
    required this.body,
  });

  final String url;
  final String method;
  final int statusCode;
  final String reasonPhrase;
  final Map<String, String> headers;
  final Uint8List body;

  static Map<String, String> _headersOf(Object? raw) {
    if (raw is! Map) {
      return const <String, String>{};
    }
    final Map<String, String> result = <String, String>{};
    raw.forEach((Object? key, Object? value) {
      if (key is String && value is String) {
        result[key] = value;
      }
    });
    return result;
  }

  static Uint8List _bytesOf(Object? raw) {
    if (raw is Uint8List) {
      return raw;
    }
    if (raw is ByteData) {
      return raw.buffer.asUint8List(raw.offsetInBytes, raw.lengthInBytes);
    }
    return Uint8List(0);
  }

  static WebViewResponse? tryParse(Map<Object?, Object?> payload) {
    final Object? url = payload['url'];
    if (url is! String) {
      return null;
    }
    return WebViewResponse(
      url: url,
      method: payload['method'] as String? ?? '',
      statusCode: payload['statusCode'] as int? ?? 0,
      reasonPhrase: payload['reasonPhrase'] as String? ?? '',
      headers: _headersOf(payload['headers']),
      body: _bytesOf(payload['body']),
    );
  }

  @override
  String toString() =>
      'WebViewResponse($method $url → $statusCode $reasonPhrase)';
}

/// WebView2 控制器
///
/// 每个实例由原生侧分配一个整数 ID（见 [id]），实例方法都作用于该 ID。
/// 坐标与尺寸统一使用逻辑像素（DIP），原生侧按窗口所在显示器的 DPI 换算。
///
/// 通过 [WebViewController.create] 获取控制器，再交给 `WebviewWidget` 使用：
///
/// ```dart
/// final WebViewController controller = await WebViewController.create(
///   config: WebViewConfig(initialUrl: 'https://flutter.dev'),
/// );
/// // ...
/// WebviewWidget(controller: controller);
/// ```
///
/// 仅 Windows 平台可用，其他平台调用会抛 [MissingPluginException]。
class WebViewController {
  WebViewController._(this.id);

  /// 原生侧分配的实例 ID
  final int id;

  static const MethodChannel _channel = MethodChannel('widget_webview');
  static const EventChannel _eventChannel =
      EventChannel('widget_webview/events');

  // ── 事件 ──

  /// 全局共享的事件流
  ///
  /// 原生侧只维护一个事件接收端，因此这里必须复用同一条广播流，
  /// 否则后订阅者会把先前的订阅挤出。
  static Stream<WebViewEvent>? _sharedEvents;

  /// 订阅全部实例的事件流
  ///
  /// 事件带有 [WebViewEvent.id]，可据此区分来源实例。
  static Stream<WebViewEvent> get events => _sharedEvents ??= _eventChannel
      .receiveBroadcastStream()
      .map(WebViewEvent.tryParse)
      .where((WebViewEvent? event) => event != null)
      .cast<WebViewEvent>();

  // ── JS 绑定 ──

  /// 已注册的 Dart 侧处理函数，键为 JS 端使用的方法名
  final Map<String, FutureOr<Object?> Function(List<Object?> args)> _bindings =
      <String, FutureOr<Object?> Function(List<Object?> args)>{};
  StreamSubscription<WebViewNativeCall>? _nativeCallSubscription;

  // ── 创建与销毁 ──

  /// 创建一个 WebView2 实例并返回控制器
  ///
  /// [x]、[y]、[width]、[height] 为相对 Flutter 视图客户区的逻辑坐标。
  /// 创建过程是异步的，返回后即可用于后续调用；创建失败时抛出
  /// [PlatformException]。
  static Future<WebViewController> create({
    WebViewConfig config = const WebViewConfig(),
    int x = 0,
    int y = 0,
    int width = 0,
    int height = 0,
  }) async {
    final int? id = await _channel.invokeMethod<int>(
      'create',
      <String, Object?>{
        'config': config.toMap(),
        'x': x,
        'y': y,
        'width': width,
        'height': height,
      },
    );
    return WebViewController._(id ?? -1);
  }

  /// 销毁实例并释放全部原生资源，可重复调用
  Future<void> dispose() async {
    _bindings.clear();
    await _nativeCallSubscription?.cancel();
    _nativeCallSubscription = null;
    await _channel.invokeMethod<void>('dispose', <String, Object?>{'id': id});
  }

  // ── 布局与显示 ──

  /// 更新位置与尺寸（逻辑像素）
  Future<void> setBounds({
    required int x,
    required int y,
    required int width,
    required int height,
  }) =>
      _channel.invokeMethod<void>('setBounds', <String, Object?>{
        'id': id,
        'x': x,
        'y': y,
        'width': width,
        'height': height,
      });

  /// 显示或隐藏 WebView
  Future<void> setVisible(bool visible) => _channel.invokeMethod<void>(
        'setVisible',
        <String, Object?>{'id': id, 'visible': visible},
      );

  /// 按可见区域裁剪原生子窗口
  ///
  /// [rect] 是相对控件左上角的逻辑像素区域，落在区域外的部分不会绘制、
  /// 也不会响应鼠标。传 null 取消裁剪、恢复完整窗口。
  ///
  /// 一般不需要手动调用：[WebviewWidget] 会自动把控件在裁剪链中的可见矩形
  /// 下发到这里，避免原生子窗口溢出滚动区域盖住其它内容。
  Future<void> setClipRect(Rect? rect) => _channel.invokeMethod<void>(
        'setClipRect',
        <String, Object?>{
          'id': id,
          'rect': rect == null
              ? null
              : <String, Object?>{
                  'x': rect.left.round(),
                  'y': rect.top.round(),
                  'width': rect.width.round(),
                  'height': rect.height.round(),
                },
        },
      );

  /// 当前是否可见
  Future<bool> isVisible() async =>
      await _channel.invokeMethod<bool>(
        'isVisible',
        <String, Object?>{'id': id},
      ) ??
      false;

  /// 设置鼠标穿透
  ///
  /// 开启后 WebView 不再接收任何鼠标事件，点击、滚轮都会落到下层的 Flutter
  /// 内容上，页面内部的交互随之失效；关闭后恢复正常。
  Future<void> setClickThrough(bool enable) => _channel.invokeMethod<void>(
        'setClickThrough',
        <String, Object?>{'id': id, 'enable': enable},
      );

  /// 当前是否开启了鼠标穿透
  Future<bool> isClickThrough() async =>
      await _channel.invokeMethod<bool>(
        'isClickThrough',
        <String, Object?>{'id': id},
      ) ??
      false;

  /// 把焦点交给 WebView（页面可接收键盘输入）
  Future<void> setFocus() =>
      _channel.invokeMethod<void>('setFocus', <String, Object?>{'id': id});

  /// 设置页面缩放系数
  Future<void> setZoomFactor(double factor) => _channel.invokeMethod<void>(
        'setZoomFactor',
        <String, Object?>{'id': id, 'factor': factor},
      );

  /// 当前缩放系数
  Future<double> getZoomFactor() async =>
      await _channel.invokeMethod<double>(
        'getZoomFactor',
        <String, Object?>{'id': id},
      ) ??
      1.0;

  // ── 页面操作 ──

  /// 导航到指定地址，返回是否已下发导航请求
  Future<bool> navigate(String url) async =>
      await _channel.invokeMethod<bool>(
        'navigate',
        <String, Object?>{'id': id, 'url': url},
      ) ??
      false;

  /// 加载一段 HTML 文本
  Future<bool> navigateToString(String html) async =>
      await _channel.invokeMethod<bool>(
        'navigateToString',
        <String, Object?>{'id': id, 'html': html},
      ) ??
      false;

  /// 向页面发送 JSON 消息，页面通过 `chrome.webview.addEventListener` 接收
  Future<bool> postWebMessage(String json) async =>
      await _channel.invokeMethod<bool>(
        'postWebMessage',
        <String, Object?>{'id': id, 'json': json},
      ) ??
      false;

  /// 向主 frame 与全部子 frame 广播 JSON 消息
  Future<bool> postWebMessageToAllFrames(String json) async =>
      await _channel.invokeMethod<bool>(
        'postWebMessageToAllFrames',
        <String, Object?>{'id': id, 'json': json},
      ) ??
      false;

  /// 在当前页面执行脚本，返回执行结果的 JSON 文本
  ///
  /// 结果以 JSON 编码，例如脚本返回字符串 `"ok"` 时得到 `"\"ok\""`。
  Future<String> executeScript(String script) async =>
      await _channel.invokeMethod<String>(
        'executeScript',
        <String, Object?>{'id': id, 'script': script},
      ) ??
      '';

  /// 注册在每次文档创建后自动执行的脚本，返回脚本 ID
  Future<String> addScriptOnDocumentCreated(String script) async =>
      await _channel.invokeMethod<String>(
        'addScriptOnDocumentCreated',
        <String, Object?>{'id': id, 'script': script},
      ) ??
      '';

  // ── JS 绑定 ──

  /// 把 Dart 函数暴露给页面，JS 端通过 `window.native[name](...)` 调用
  ///
  /// 调用会返回 Promise，[handler] 的返回值作为 Promise 的成功值；
  /// 抛出的异常会作为 Promise 的失败原因。参数与返回值都必须可 JSON 序列化。
  ///
  /// 不传 [handler] 时，调用会被转发到 [nativeCalls] 流，
  /// 由调用方通过 [resolveNativeCall] 手动回应。
  ///
  /// ```dart
  /// await controller.bindMethod('getVersion', (List<Object?> args) {
  ///   return <String, Object?>{'version': '1.2.0'};
  /// });
  /// ```
  Future<void> bindMethod(
    String name, [
    FutureOr<Object?> Function(List<Object?> args)? handler,
  ]) async {
    if (handler != null) {
      _bindings[name] = handler;
      _ensureNativeCallSubscription();
    }
    await _channel.invokeMethod<void>(
      'bind',
      <String, Object?>{'id': id, 'name': name},
    );
  }

  /// 解绑一个已注册的 JS 函数
  Future<void> unbindMethod(String name) async {
    _bindings.remove(name);
    await _channel.invokeMethod<void>(
      'unbind',
      <String, Object?>{'id': id, 'name': name},
    );
  }

  /// 当前已绑定的方法名列表
  Future<List<String>> getBoundMethods() async {
    final List<Object?>? names = await _channel.invokeMethod<List<Object?>>(
      'getBoundNames',
      <String, Object?>{'id': id},
    );
    return names?.whereType<String>().toList() ?? <String>[];
  }

  /// 页面发起但尚未回应的原生调用流
  ///
  /// 仅包含通过 [bindMethod] 绑定、但没有提供 [handler] 的方法调用。
  Stream<WebViewNativeCall> get nativeCalls => WebViewController.events
      .where((WebViewEvent event) =>
          event.id == id && event.type == WebViewEventType.nativeCall)
      .map((WebViewEvent event) => WebViewNativeCall._(
            controller: this,
            callId: event.payload['callId'] as String? ?? '',
            name: event.payload['name'] as String? ?? '',
            args: _decodeArgs(event.payload['args']),
          ));

  /// 回应一次被转发到 Dart 的原生调用
  ///
  /// [result] 需可 JSON 序列化；提供 [error] 时页面侧的 Promise 会失败。
  Future<bool> resolveNativeCall(
    String callId, {
    Object? result,
    String? error,
  }) async =>
      await _channel.invokeMethod<bool>('resolveNativeCall', <String, Object?>{
        'id': id,
        'callId': callId,
        'ok': error == null,
        'result': _encodeJson(result),
        'error': error ?? '',
      }) ??
      false;

  void _ensureNativeCallSubscription() {
    _nativeCallSubscription ??= nativeCalls.listen(
      (WebViewNativeCall call) async {
        final FutureOr<Object?> Function(List<Object?> args)? handler =
            _bindings[call.name];
        if (handler == null) {
          return;
        }
        try {
          final Object? value = await handler(call.args);
          await resolveNativeCall(call.callId, result: value);
        } catch (error) {
          await resolveNativeCall(call.callId, error: error.toString());
        }
      },
    );
  }

  static List<Object?> _decodeArgs(Object? raw) {
    if (raw is! String || raw.isEmpty) {
      return <Object?>[];
    }
    try {
      final Object? decoded = jsonDecode(raw);
      return decoded is List<Object?> ? decoded : <Object?>[];
    } catch (_) {
      return <Object?>[];
    }
  }

  static String _encodeJson(Object? value) {
    try {
      return jsonEncode(value);
    } catch (_) {
      return jsonEncode(<String, Object?>{'value': value.toString()});
    }
  }

  // ── 请求拦截 ──

  /// 添加 Web 资源过滤器
  ///
  /// [uri] 支持通配符，如 `*`（全部请求）、`https://*.example.com/*`。
  /// 只有匹配过滤器的请求才会进入拦截或响应监听流程。
  Future<bool> addWebResourceRequestedFilter(
    String uri, {
    WebResourceContext context = WebResourceContext.all,
  }) async =>
      await _channel.invokeMethod<bool>(
        'addWebResourceRequestedFilter',
        <String, Object?>{'id': id, 'uri': uri, 'context': context.value},
      ) ??
      false;

  /// 移除 Web 资源过滤器
  Future<bool> removeWebResourceRequestedFilter(
    String uri, {
    WebResourceContext context = WebResourceContext.all,
  }) async =>
      await _channel.invokeMethod<bool>(
        'removeWebResourceRequestedFilter',
        <String, Object?>{'id': id, 'uri': uri, 'context': context.value},
      ) ??
      false;

  /// 开启或关闭请求拦截
  ///
  /// 开启后，匹配过滤器的请求会被原生侧挂起并通过 [requests] 下发，
  /// 必须逐个回应；关闭时所有挂起的请求会被自动放行。
  Future<void> setRequestInterception(bool enabled) =>
      _channel.invokeMethod<void>(
        'setRequestInterception',
        <String, Object?>{'id': id, 'enabled': enabled},
      );

  /// 开启或关闭响应监听（只读，无法修改响应内容）
  Future<void> setResponseObserving(bool enabled) =>
      _channel.invokeMethod<void>(
        'setResponseObserving',
        <String, Object?>{'id': id, 'enabled': enabled},
      );

  /// 本实例被拦截的请求流
  ///
  /// 仅在 [setRequestInterception] 开启后产生事件。每个请求都处于挂起状态，
  /// 必须调用 [WebViewRequest.allow]、[WebViewRequest.respond] 或
  /// [WebViewRequest.block] 回应，否则页面加载会一直等待。
  ///
  /// ```dart
  /// controller.requests.listen((WebViewRequest request) async {
  ///   if (request.url.contains('/api/')) {
  ///     await request.respond(
  ///       body: Uint8List.fromList(utf8.encode('{"ok":true}')),
  ///     );
  ///   } else {
  ///     await request.allow();
  ///   }
  /// });
  /// ```
  Stream<WebViewRequest> get requests => WebViewController.events
      .where((WebViewEvent event) =>
          event.id == id && event.type == WebViewEventType.webResourceRequested)
      .map((WebViewEvent event) => WebViewRequest._(
            controller: this,
            requestId: event.payload['requestId'] as int? ?? -1,
            url: event.payload['url'] as String? ?? '',
            method: event.payload['method'] as String? ?? '',
            headers: WebViewResponse._headersOf(event.payload['headers']),
            body: WebViewResponse._bytesOf(event.payload['body']),
            resourceContext: WebResourceContext.fromValue(
              event.payload['context'] as int? ?? 0,
            ),
          ));

  /// 本实例收到的响应流（需先调用 [setResponseObserving]）
  Stream<WebViewResponse> get responses => WebViewController.events
      .where((WebViewEvent event) =>
          event.id == id &&
          event.type == WebViewEventType.webResourceResponseReceived)
      .map((WebViewEvent event) => WebViewResponse.tryParse(event.payload))
      .where((WebViewResponse? response) => response != null)
      .cast<WebViewResponse>();

  Future<void> _resolveRequest({
    required int requestId,
    required bool allow,
    required int statusCode,
    required String reasonPhrase,
    required Map<String, String> headers,
    required Uint8List? body,
  }) =>
      _channel.invokeMethod<void>('resolveRequest', <String, Object?>{
        'id': id,
        'requestId': requestId,
        'allow': allow,
        'statusCode': statusCode,
        'reasonPhrase': reasonPhrase,
        'headers': headers,
        'body': body ?? Uint8List(0),
      });

  /// 后退
  Future<void> goBack() =>
      _channel.invokeMethod<void>('goBack', <String, Object?>{'id': id});

  /// 前进
  Future<void> goForward() =>
      _channel.invokeMethod<void>('goForward', <String, Object?>{'id': id});

  /// 是否可以后退
  Future<bool> canGoBack() async =>
      await _channel.invokeMethod<bool>(
        'canGoBack',
        <String, Object?>{'id': id},
      ) ??
      false;

  /// 是否可以前进
  Future<bool> canGoForward() async =>
      await _channel.invokeMethod<bool>(
        'canGoForward',
        <String, Object?>{'id': id},
      ) ??
      false;

  /// 重新加载当前页面
  Future<void> reload() =>
      _channel.invokeMethod<void>('reload', <String, Object?>{'id': id});

  /// 停止当前导航
  Future<void> stop() =>
      _channel.invokeMethod<void>('stop', <String, Object?>{'id': id});

  /// 打开开发者工具窗口
  Future<void> openDevTools() =>
      _channel.invokeMethod<void>('openDevTools', <String, Object?>{'id': id});

  // ── 状态查询 ──

  /// 当前页面的地址
  Future<String> getSource() async =>
      await _channel.invokeMethod<String>(
        'getSource',
        <String, Object?>{'id': id},
      ) ??
      '';

  /// 当前页面的标题
  Future<String> getDocumentTitle() async =>
      await _channel.invokeMethod<String>(
        'getDocumentTitle',
        <String, Object?>{'id': id},
      ) ??
      '';

  /// WebView2 浏览器版本号
  Future<String> getBrowserVersion() async =>
      await _channel.invokeMethod<String>(
        'getBrowserVersion',
        <String, Object?>{'id': id},
      ) ??
      '';

  /// 设置 User-Agent
  Future<bool> setUserAgent(String userAgent) async =>
      await _channel.invokeMethod<bool>(
        'setUserAgent',
        <String, Object?>{'id': id, 'userAgent': userAgent},
      ) ??
      false;

  /// 读取当前 User-Agent
  Future<String> getUserAgent() async =>
      await _channel.invokeMethod<String>(
        'getUserAgent',
        <String, Object?>{'id': id},
      ) ??
      '';

  /// 字符串转换为字节数组
  static Uint8List strToBytes(String str) {
    return Uint8List.fromList(utf8.encode(str));
  }

  /// 字节数组转换为字符串
  static String bytesToStr(Uint8List bytes) {
    return utf8.decode(bytes);
  }
}

/// 把 Flutter 资源（`rootBundle` 中的文件）当作一个本地站点来服务
///
/// 做法是给 WebView 挂一个形如 `http://<hostName>/*` 的资源过滤器，开启请求
/// 拦截后，凡是命中该域名的请求都由 Dart 侧直接从资源包读取内容并回写响应，
/// 因此页面可以正常使用相对路径、同源 `fetch`、`localStorage` 等能力，而不必
/// 依赖真实可访问的域名或本地 HTTP 服务器。
///
/// 使用顺序：先 [addFilter]，再 [WebViewController.setRequestInterception]，
/// 最后在 `requests` 流里调用 [handleRequest]。三者缺一都会退化成真实网络请求。
///
/// ```dart
/// final AssetService service =
///     AssetService(hostName: 'app.test', prefix: 'assets/html');
/// await service.addFilter(controller);
/// await controller.setRequestInterception(true);
/// controller.requests.listen((WebViewRequest request) {
///   service.handleRequest(request);
/// });
/// controller.navigate(service.getUrl('/index.html'));
/// ```
class AssetService {
  /// 虚拟站点使用的域名，例如 `app.test`
  ///
  /// 只需形状合法即可，不需要真实解析，也不需要备案或证书；
  /// 但必须与页面里写死的绝对地址保持一致，否则不会被过滤器命中。
  final String hostName;

  /// 资源在 `rootBundle` 中的目录前缀（已去掉首尾 `/`）
  ///
  /// 例如 `assets/html` 表示请求 `/index.html` 时读取
  /// `assets/html/index.html`；页面里的相对路径会原样拼在该前缀之后。
  final String pathPrefix;

  /// 虚拟站点根地址，由 [hostName] 拼接而成（`http://<hostName>`）
  final String baseUrl;

  /// 创建资源服务
  ///
  /// [prefix] 允许带首尾斜杠，内部会用 [normalizePath] 规整。
  AssetService({
    required this.hostName,
    required String prefix,
  })  : baseUrl = 'http://$hostName',
        pathPrefix = normalizePath(prefix);

  /// 去掉路径首尾的所有 `/`
  ///
  /// 用于把用户传入的前缀统一成可直接拼接的形式，
  /// 避免出现 `assets//html//index.html` 这类重复分隔符。
  static String normalizePath(String path) {
    while (path.startsWith('/')) {
      path = path.substring(1);
    }
    while (path.endsWith('/')) {
      path = path.substring(0, path.length - 1);
    }
    return path;
  }

  /// 为 [controller] 注册 `http://<hostName>/*` 的资源过滤器
  ///
  /// 只有命中过滤器的请求才会进入拦截流程，因此这一步必须在导航之前完成。
  /// 与 [removeFilter] 成对使用，过滤器按 URI 模式匹配，重复添加同一模式不会叠加。
  Future<void> addFilter(WebViewController controller) async {
    await controller.addWebResourceRequestedFilter('$baseUrl/*');
  }

  /// 移除 [addFilter] 注册的过滤器
  ///
  /// 移除后该域名不再进入拦截流程，请求会走真实网络；通常在销毁控制器前调用。
  Future<void> removeFilter(WebViewController controller) async {
    await controller.removeWebResourceRequestedFilter('$baseUrl/*');
  }

  /// 拼出虚拟站点下的完整地址，供 `navigate` 等方法使用
  ///
  /// [path] 需以 `/` 开头，例如 `getUrl('/index.html')`
  /// 返回 `http://app.test/index.html`。
  String getUrl(String path) => '$baseUrl$path';

  /// 处理一条被拦截的请求，尝试用资源包里的文件作答
  ///
  /// 匹配顺序：
  /// 1. 原样按 `pathPrefix + 请求路径` 读取文件（覆盖 `index.html`、图片、CSS 等）；
  /// 2. 请求路径不带扩展名时，依次尝试补 `/index.html`、补 `.html`，并用
  ///    一段跳转页把地址重写到真实文件名，从而让页面拿到正确的相对路径基准；
  /// 3. 全部失败则走 [otherCallback]，未处理则由内部返回 404 文本响应。
  ///
  /// 返回 `true` 表示请求已由本服务回应（成功内容或 404），调用方无需再处理；
  /// 返回 `false` 表示 URL 不属于本虚拟站点，请求仍处于挂起状态，调用方必须
  /// 自行调用 [WebViewRequest.allow]、[WebViewRequest.block] 等回应，否则页面
  /// 会一直停在加载中。
  ///
  /// [otherCallback] 在资源未命中时被调用，返回 `true` 表示调用方已自行回应
  /// 该请求（例如转发到接口），此时不会再返回 404。
  Future<bool> handleRequest(
    WebViewRequest req, {
    bool Function(WebViewRequest)? otherCallback,
  }) async {
    if (!req.url.startsWith(baseUrl)) return false;
    String path = req.url.replaceFirst(baseUrl, '');
    ByteData? data;
    try {
      data = await rootBundle.load(pathPrefix + path);
      await req.respond(
        headers: {'Content-Type': guessContentType(path)},
        body: WebViewResponse._bytesOf(data),
      );
      return true;
      // ignore: empty_catches
    } catch (e) {}

    // 资源未命中时的兜底：先交给 otherCallback，否则回 404
    defaultResponse() async {
      if (otherCallback != null) {
        if (otherCallback(req)) return;
      }
      await req.respond(
        statusCode: 404,
        headers: {'Content-Type': guessContentType('.txt')},
        body: Uint8List.fromList(utf8.encode('404 Not Found')),
      );
    }

    // 带扩展名说明用户要的是具体文件，不做目录/无扩展名推断
    int dotPos = path.lastIndexOf('.');
    if (dotPos > -1) {
      await defaultResponse();
      return true;
    }
    while (path.endsWith('/')) {
      path = path.substring(0, path.length - 1);
    }

    // 目录请求补 index.html
    try {
      data = await rootBundle.load('$pathPrefix$path/index.html');
      await req.respond(
        headers: {'Content-Type': guessContentType('.html')},
        body: _redirectPage('$path/index.html'),
      );
      return true;
      // ignore: empty_catches
    } catch (e) {}

    // 无扩展名请求补 .html
    try {
      data = await rootBundle.load('$pathPrefix$path.html');
      await req.respond(
        headers: {'Content-Type': guessContentType('.html')},
        body: _redirectPage('$path.html'),
      );
      return true;
      // ignore: empty_catches
    } catch (e) {}

    await defaultResponse();
    return true;
  }

  /// 生成一段只做地址重写的空壳页面
  ///
  /// 用于把 `/about` 这类无扩展名地址重定向到 `/about.html`，
  /// 同时保留原始 query，使页面内的相对路径仍以目录为基准解析。
  Uint8List _redirectPage(String path) {
    final String html = '''<html>
<head><title>Redirect</title></head>
<body><script>
  var params = window.location.search; 
  window.location.href = '$path' + params;
</script></body>
</html>''';
    return Uint8List.fromList(utf8.encode(html));
  }

  /// 按文件扩展名推断响应的 `Content-Type`
  ///
  /// 扩展名不区分大小写；文本类会带上 `charset=utf-8`，因为资源包里的内容
  /// 通常按 UTF-8 存储，缺省字符集会让中文在 WebView 中显示为乱码。
  /// 无法识别时返回 `application/octet-stream`，交由浏览器按二进制处理。
  static String guessContentType(String path) {
    final int dotPos = path.lastIndexOf('.');
    String ext = '';
    if (dotPos > -1) {
      ext = path.substring(dotPos);
      ext = ext.toLowerCase();
    }

    if (ext == ".html" || ext == ".htm") return "text/html; charset=utf-8";
    if (ext == ".css") return "text/css; charset=utf-8";
    if (ext == ".js" || ext == ".mjs") {
      return "application/javascript; charset=utf-8";
    }
    if (ext == ".json") return "application/json; charset=utf-8";
    if (ext == ".txt" || ext == ".log") return "text/plain; charset=utf-8";
    if (ext == ".csv") return "text/csv; charset=utf-8";
    if (ext == ".xml") return "application/xml; charset=utf-8";
    if (ext == ".pdf") return "application/pdf";
    if (ext == ".zip") return "application/zip";
    if (ext == ".wasm") return "application/wasm";

    if (ext == ".svg") return "image/svg+xml";
    if (ext == ".png") return "image/png";
    if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
    if (ext == ".gif") return "image/gif";
    if (ext == ".webp") return "image/webp";
    if (ext == ".ico") return "image/x-icon";
    if (ext == ".bmp") return "image/bmp";

    if (ext == ".woff") return "font/woff";
    if (ext == ".woff2") return "font/woff2";
    if (ext == ".ttf") return "font/ttf";
    if (ext == ".otf") return "font/otf";

    if (ext == ".mp4") return "video/mp4";
    if (ext == ".webm") return "video/webm";

    if (ext == ".mp3") return "audio/mpeg";
    if (ext == ".wav") return "audio/wav";
    if (ext == ".ogg") return "audio/ogg";
    if (ext == ".flac") return "audio/flac";
    if (ext == ".m4a" || ext == ".aac") return "audio/mp4";
    if (ext == ".opus") return "audio/ogg";
    if (ext == ".wma") return "audio/x-ms-wma";
    return "application/octet-stream";
  }
}
