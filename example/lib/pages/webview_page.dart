import 'dart:async';

import 'package:flutter/material.dart';
import 'package:windows_plus/windows_plus.dart';

import '../common.dart';

/// WebView2 演示：创建销毁、导航、脚本、消息、JS 绑定、请求拦截与资源服务
class WebViewPage extends StatefulWidget {
  const WebViewPage({required this.active, super.key});

  /// 当前标签页是否处于选中状态，用于同步 WebView 的显示与隐藏
  final bool active;

  @override
  State<WebViewPage> createState() => _WebViewPageState();
}

class _WebViewPageState extends State<WebViewPage> with DemoLogMixin {
  WebViewController? _controller;
  AssetService? _assetService;
  final List<StreamSubscription<Object?>> _subscriptions =
      <StreamSubscription<Object?>>[];
  bool _intercept = false;
  bool _observe = false;
  bool _creating = false;
  double _zoom = 1.0;
  String _status = '未创建';

  @override
  void initState() {
    super.initState();
    // WebView2 是原生子窗口，未进入本页时不创建实例
    if (widget.active) {
      _create();
    }
  }

  @override
  void didUpdateWidget(WebViewPage oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (widget.active && _controller == null) {
      log('进入 WebView 标签，开始创建实例');
      _create();
    }
  }

  @override
  void dispose() {
    _disposeController();
    super.dispose();
  }

  Future<void> _create() async {
    if (_controller != null || _creating) {
      return;
    }
    _creating = true;
    try {
      final WebViewController controller = await WebViewController.create(
        config: const WebViewConfig(
          devToolsEnabled: true,
          consoleEnabled: true,
          zoomControlEnabled: true,
          defaultContextMenusEnabled: true,
          disableWebSecurity: true,
          transparentBackground: true,
        ),
        width: 900,
        height: 320,
      );
      // 把 assets/html 目录当作 http://app.test 这个虚拟站点来服务
      final AssetService service =
          AssetService(hostName: 'app.test', prefix: 'assets/html');
      await service.addFilter(controller);
      // 额外注册一个专门用来演示 block() 的域名
      await controller.addWebResourceRequestedFilter('http://blocked.test/*');
      await controller.setRequestInterception(true);
      await _bindDemoMethods(controller);
      _subscriptions.add(controller.requests.listen(
        _handleRequest,
        onError: (Object error) => log('请求流错误 ✗ $error'),
      ));
      _subscriptions.add(controller.responses.listen(
        (WebViewResponse response) => log('响应 → $response'),
        onError: (Object error) => log('响应流错误 ✗ $error'),
      ));
      _subscriptions.add(controller.nativeCalls.listen(
        _handleNativeCall,
        onError: (Object error) => log('原生调用流错误 ✗ $error'),
      ));
      if (!mounted) {
        await controller.dispose();
        return;
      }
      setState(() {
        _controller = controller;
        _assetService = service;
        _intercept = true;
        _status = '已创建';
      });
      log('WebView 已创建');
      log('浏览器版本 → ${await controller.getBrowserVersion()}');
      await _loadAssetPage();
    } catch (error) {
      log('创建 WebView 失败 ✗ $error');
    } finally {
      _creating = false;
    }
  }

  Future<void> _bindDemoMethods(WebViewController controller) async {
    // 有处理函数：页面调用后立即由 Dart 回应
    await controller.bindMethod('getVersion', (List<Object?> args) {
      return <String, Object?>{
        'version': '1.0.0',
        'receivedArgs': args,
        'time': DateTime.now().toIso8601String(),
      };
    });
    // 无处理函数：调用会进入 nativeCalls 流，由本页手动回应
    await controller.bindMethod('manualCall');
  }

  Future<void> _handleNativeCall(WebViewNativeCall call) async {
    log('页面调用 Dart → ${call.name}(${call.args})');
    await Future<void>.delayed(const Duration(milliseconds: 300));
    await call.resolve(<String, Object?>{
      'answer': '这是 Dart 侧手动回应的结果',
      'method': call.name,
    });
  }

  Future<void> _handleRequest(WebViewRequest request) async {
    if (request.isResolved) {
      return;
    }
    try {
      if (request.url.startsWith('http://blocked.test')) {
        await request.block(
          body: WebViewController.strToBytes('该域名已被 Dart 侧拦截'),
        );
        log('已拒绝 → ${request.url}');
        return;
      }
      if (request.url.contains('/api/demo.json')) {
        await request.respond(
          headers: const <String, String>{
            'Content-Type': 'application/json; charset=utf-8',
          },
          body: WebViewController.strToBytes(
            '{"from":"dart","ok":true,"items":[1,2,3]}',
          ),
        );
        log('已伪造响应 → ${request.url}');
        return;
      }
      final bool handled = await _assetService?.handleRequest(request) ?? false;
      if (!handled) {
        await request.allow();
      }
      log('请求 → ${request.method} ${request.url}');
    } catch (error) {
      log('处理请求失败 ✗ $error');
      await request.allow();
    }
  }

  Future<void> _disposeController() async {
    final WebViewController? controller = _controller;
    if (controller == null) {
      return;
    }
    _controller = null;
    for (final StreamSubscription<Object?> subscription in _subscriptions) {
      await subscription.cancel();
    }
    _subscriptions.clear();
    await _assetService?.removeFilter(controller);
    _assetService = null;
    await controller.dispose();
    log('WebView 已销毁');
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

  Future<void> _loadAssetPage() async {
    final WebViewController? controller = _controller;
    final AssetService? service = _assetService;
    if (controller == null || service == null) {
      return;
    }
    if (!_intercept) {
      log('提示：资源虚拟站点依赖请求拦截，请先开启拦截');
    }
    await controller.navigate(service.getUrl('/index.html'));
  }

  Future<void> _loadHtmlDemo() async {
    final WebViewController? controller = _controller;
    if (controller == null) {
      return;
    }
    await controller.navigateToString(_demoHtml);
    log('已加载内联 HTML');
  }

  Future<void> _fakeApiRequest() async {
    final WebViewController? controller = _controller;
    if (controller == null) {
      return;
    }
    final String result = await controller.executeScript(
      "fetch('/api/demo.json').then(r => r.text()).then(t => t)"
      " .catch(e => '失败: ' + e)",
    );
    log('fetch /api/demo.json → $result');
  }

  Future<void> _blockedRequest() async {
    final WebViewController? controller = _controller;
    if (controller == null) {
      return;
    }
    final String result = await controller.executeScript(
      "fetch('http://blocked.test/secret').then(r => r.status)"
      " .then(s => '状态码 ' + s).catch(e => '失败: ' + e)",
    );
    log('fetch blocked.test → $result');
  }

  Future<void> _refreshStatus() async {
    final WebViewController? controller = _controller;
    if (controller == null) {
      return;
    }
    try {
      final String source = await controller.getSource();
      final String title = await controller.getDocumentTitle();
      final String version = await controller.getBrowserVersion();
      final double zoom = await controller.getZoomFactor();
      final bool back = await controller.canGoBack();
      final bool forward = await controller.canGoForward();
      final bool visible = await controller.isVisible();
      if (!mounted) {
        return;
      }
      setState(() {
        _zoom = zoom;
        _status = '地址：$source\n标题：$title\n浏览器：$version\n'
            '可后退：$back  可前进：$forward  可见：$visible';
      });
    } catch (error) {
      log('读取状态失败 ✗ $error');
    }
  }

  String get _demoHtml => '''
<!DOCTYPE html>
<html>
<head>
<meta charset="utf-8">
<style>
  body { font-family: "Microsoft YaHei", sans-serif; margin: 0; padding: 16px;
         background: #f7f9fc; color: #1f2329; }
  h3 { margin: 0 0 12px; font-size: 15px; }
  button { margin: 0 8px 8px 0; padding: 6px 10px; font-size: 12px;
           border: 1px solid #c9cdd4; border-radius: 6px; background: #fff;
           cursor: pointer; }
  button:hover { background: #eef2f8; }
  pre { background: #fff; border: 1px solid #e5e6eb; border-radius: 8px;
        padding: 10px; font-size: 12px; white-space: pre-wrap; }
</style>
</head>
<body>
  <h3>windows_plus WebView2 内联页面</h3>
  <div>
    <button onclick="callGetVersion()">调用 getVersion（Dart 自动回应）</button>
    <button onclick="callManual()">调用 manualCall（Dart 手动回应）</button>
    <button onclick="sendMessage()">postMessage 给 Dart</button>
    <button onclick="logToConsole()">输出 console 日志</button>
    <button onclick="fetchApi()">fetch 被拦截的 API</button>
  </div>
  <pre id="out">等待操作…</pre>
<script>
  const out = document.getElementById('out');
  function print(v) { out.textContent = v; }
  async function callGetVersion() {
    try {
      const result = await window.native.getVersion({ from: 'js' });
      print('getVersion 返回：' + JSON.stringify(result));
    } catch (e) { print('getVersion 失败：' + e); }
  }
  async function callManual() {
    try {
      const result = await window.native.manualCall('hello');
      print('manualCall 返回：' + JSON.stringify(result));
    } catch (e) { print('manualCall 失败：' + e); }
  }
  function sendMessage() {
    window.chrome.webview.postMessage({ type: 'hello', time: Date.now() });
    print('已向 Dart 发送 webMessage');
  }
  function logToConsole() {
    console.log('来自页面的普通日志');
    console.warn('来自页面的警告');
    console.error('来自页面的错误');
    print('已输出三条 console 日志');
  }
  async function fetchApi() {
    try {
      const text = await (await fetch('/api/demo.json')).text();
      print('fetch 结果：' + text);
    } catch (e) { print('fetch 失败：' + e); }
  }
</script>
</body>
</html>
''';

  @override
  Widget build(BuildContext context) {
    final WebViewController? controller = _controller;
    return DemoPage(
      logLines: logs,
      onClearLog: clearLogs,
      children: <Widget>[
        DemoSection(
          title: '生命周期',
          subtitle: 'create / dispose / setVisible / isVisible / setFocus',
          children: <Widget>[
            DemoAction(
              label: '创建',
              icon: Icons.play_arrow,
              onPressed: controller == null ? _create : null,
            ),
            DemoAction(
              label: '销毁',
              icon: Icons.stop,
              onPressed: controller == null
                  ? null
                  : () => _run('dispose()', () async {
                        await _disposeController();
                        if (!mounted) {
                          return;
                        }
                        setState(() => _status = '未创建');
                      }),
            ),
            DemoAction(
              label: '显示',
              onPressed: controller == null
                  ? null
                  : () => _run(
                        'setVisible(true)',
                        () => controller.setVisible(true),
                      ),
            ),
            DemoAction(
              label: '隐藏',
              onPressed: controller == null
                  ? null
                  : () => _run(
                        'setVisible(false)',
                        () => controller.setVisible(false),
                      ),
            ),
            DemoAction(
              label: '聚焦',
              onPressed: controller == null
                  ? null
                  : () => _run('setFocus()', controller.setFocus),
            ),
            DemoAction(
              label: '开启穿透',
              onPressed: controller == null
                  ? null
                  : () => _run(
                        'setClickThrough(true)',
                        () => controller.setClickThrough(true),
                      ),
            ),
            DemoAction(
              label: '关闭穿透',
              onPressed: controller == null
                  ? null
                  : () => _run(
                        'setClickThrough(false)',
                        () => controller.setClickThrough(false),
                      ),
            ),
            DemoAction(
              label: '查询穿透',
              onPressed: controller == null
                  ? null
                  : () => _show('isClickThrough()', () async {
                        final bool enable = await controller.isClickThrough();
                        return enable ? '已开启' : '已关闭';
                      }),
            ),
          ],
        ),
        DemoSection(
          title: '导航',
          subtitle: 'navigate / navigateToString / goBack / reload',
          children: <Widget>[
            DemoAction(
              label: '本地资源页',
              icon: Icons.article_outlined,
              onPressed: controller == null ? null : _loadAssetPage,
            ),
            DemoAction(
              label: '内联 HTML',
              onPressed: controller == null ? null : _loadHtmlDemo,
            ),
            DemoAction(
              label: 'flutter.dev',
              onPressed: controller == null
                  ? null
                  : () => _run(
                        'navigate(flutter.dev)',
                        () => controller.navigate('https://flutter.dev'),
                      ),
            ),
            DemoAction(
              label: '后退',
              onPressed: controller == null
                  ? null
                  : () => _run('goBack()', controller.goBack),
            ),
            DemoAction(
              label: '前进',
              onPressed: controller == null
                  ? null
                  : () => _run('goForward()', controller.goForward),
            ),
            DemoAction(
              label: '刷新',
              onPressed: controller == null
                  ? null
                  : () => _run('reload()', controller.reload),
            ),
            DemoAction(
              label: '停止',
              onPressed: controller == null
                  ? null
                  : () => _run('stop()', controller.stop),
            ),
            DemoAction(
              label: '开发者工具',
              onPressed: controller == null
                  ? null
                  : () => _run(
                        'openDevTools()',
                        controller.openDevTools,
                      ),
            ),
          ],
        ),
        DemoSection(
          title: '脚本与消息',
          subtitle: 'executeScript / postWebMessage / bindMethod',
          children: <Widget>[
            DemoAction(
              label: '绑定 getVersion',
              onPressed: controller == null
                  ? null
                  : () => _run('bindMethod(getVersion)', () async {
                        await controller.bindMethod(
                          'getVersion',
                          (List<Object?> args) => <String, Object?>{
                            'version': '1.0.0',
                            'receivedArgs': args,
                          },
                        );
                      }),
            ),
            DemoAction(
              label: '绑定 manualCall（无处理函数）',
              onPressed: controller == null
                  ? null
                  : () => _run(
                        'bindMethod(manualCall)',
                        () => controller.bindMethod('manualCall'),
                      ),
            ),
            DemoAction(
              label: '解绑 getVersion',
              onPressed: controller == null
                  ? null
                  : () => _run(
                        'unbindMethod(getVersion)',
                        () => controller.unbindMethod('getVersion'),
                      ),
            ),
            DemoAction(
              label: '已绑定方法',
              onPressed: controller == null
                  ? null
                  : () => _show(
                        'getBoundMethods()',
                        controller.getBoundMethods,
                      ),
            ),
            DemoAction(
              label: '发送消息',
              onPressed: controller == null
                  ? null
                  : () => _run(
                        'postWebMessage()',
                        () => controller.postWebMessage(
                          '{"from":"dart","time":'
                          '${DateTime.now().millisecondsSinceEpoch}}',
                        ),
                      ),
            ),
            DemoAction(
              label: '广播消息',
              onPressed: controller == null
                  ? null
                  : () => _run(
                        'postWebMessageToAllFrames()',
                        () => controller.postWebMessageToAllFrames(
                          '{"from":"dart","broadcast":true}',
                        ),
                      ),
            ),
            DemoAction(
              label: '执行脚本',
              onPressed: controller == null
                  ? null
                  : () => _show(
                        'executeScript()',
                        () => controller.executeScript(
                          "document.getElementById('out')"
                          " ? document.getElementById('out')"
                          " .textContent = 'executeScript 写入的内容'"
                          " : 'ok'",
                        ),
                      ),
            ),
            DemoAction(
              label: '注入文档创建脚本',
              onPressed: controller == null
                  ? null
                  : () => _show(
                        'addScriptOnDocumentCreated()',
                        () => controller.addScriptOnDocumentCreated(
                          "console.log('注入脚本已执行');"
                          "window.__injected = 'yes';",
                        ),
                      ),
            ),
          ],
        ),
        DemoSection(
          title: '请求拦截与资源服务',
          subtitle: 'app.test 由资源包提供服务，blocked.test 一律拒绝',
          children: <Widget>[
            DemoSwitch(
              label: '请求拦截',
              value: _intercept,
              onChanged: (bool value) async {
                setState(() => _intercept = value);
                await _run(
                  'setRequestInterception($value)',
                  () => controller!.setRequestInterception(value),
                );
              },
            ),
            DemoSwitch(
              label: '响应监听',
              value: _observe,
              onChanged: (bool value) async {
                setState(() => _observe = value);
                await _run(
                  'setResponseObserving($value)',
                  () => controller!.setResponseObserving(value),
                );
              },
            ),
            DemoAction(
              label: 'fetch 伪造 API',
              onPressed: controller == null ? null : _fakeApiRequest,
            ),
            DemoAction(
              label: 'fetch 被拒绝域名',
              onPressed: controller == null ? null : _blockedRequest,
            ),
            DemoAction(
              label: '重新加载资源页',
              onPressed: controller == null ? null : _loadAssetPage,
            ),
          ],
        ),
        DemoSection(
          title: '状态与配置',
          subtitle: 'getSource / getDocumentTitle / UA / zoom',
          children: <Widget>[
            DemoAction(
              label: '刷新状态',
              icon: Icons.refresh,
              onPressed: controller == null ? null : _refreshStatus,
            ),
            DemoAction(
              label: '设置 UA',
              onPressed: controller == null
                  ? null
                  : () => _run('setUserAgent()', () async {
                        await controller.setUserAgent(
                          'windows_plus-demo/1.0 (Flutter)',
                        );
                      }),
            ),
            DemoAction(
              label: '读取 UA',
              onPressed: controller == null
                  ? null
                  : () => _show(
                        'getUserAgent()',
                        controller.getUserAgent,
                      ),
            ),
            SizedBox(
              width: 200,
              child: Slider(
                min: 0.5,
                max: 2,
                divisions: 6,
                value: _zoom,
                label: _zoom.toStringAsFixed(1),
                onChanged: (double value) => setState(() => _zoom = value),
                onChangeEnd: (double value) => _run(
                  'setZoomFactor($value)',
                  () => controller!.setZoomFactor(value),
                ),
              ),
            ),
            Text(
              _zoom.toStringAsFixed(1),
              style: const TextStyle(fontSize: 12),
            ),
          ],
        ),
        if (_status.isNotEmpty)
          DemoInfo(entries: <String, String>{
            '状态': _status,
          }),
        const SizedBox(height: 10),
        // WebView2 是原生子窗口，需要一个有界的占位区域。
        // 占位区域随内容滚动，控件会把可见部分自动同步为原生窗口的窗口区域，
        // 滚出滚动视口的部分既不会绘制也不会遮挡输出面板。
        SizedBox(
          height: 300,
          child: controller == null
              ? const Center(
                  child: Text(
                    '尚未创建 WebView 实例',
                    style: TextStyle(
                      fontSize: 12,
                      color: Colors.black45,
                    ),
                  ),
                )
              : WebviewWidget(
                  placeholder: Container(
                    color: Colors.green,
                    alignment: Alignment.center,
                    child: const Text('WebView2 占位区域'),
                  ),
                  controller: controller,
                  visible: widget.active,
                  onEvent: (WebViewEvent event) => _logWebViewEvent(event),
                  onError: (Object error) => log('WebView 错误 ✗ $error'),
                ),
        ),
      ],
    );
  }

  void _logWebViewEvent(WebViewEvent event) {
    switch (event.type) {
      case WebViewEventType.consoleMessage:
        log('[console.${event.level.name}] ${event.message}');
        break;
      case WebViewEventType.webMessage:
        log('webMessage → ${event.json}');
        break;
      case WebViewEventType.navigationStarting:
        log('开始导航 → ${event.url}');
        break;
      case WebViewEventType.navigationCompleted:
        log('导航完成（成功=${event.success}）');
        _refreshStatus();
        break;
      case WebViewEventType.titleChanged:
        log('标题变化 → ${event.title}');
        break;
      case WebViewEventType.newWindowRequested:
        log('请求新窗口（用户触发=${event.userInitiated}）');
        break;
      case WebViewEventType.windowCloseRequested:
        log('页面请求关闭窗口');
        break;
      default:
        log('事件 → ${event.type}');
    }
  }
}
