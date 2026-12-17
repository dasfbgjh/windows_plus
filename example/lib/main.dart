import 'dart:async';

import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';
import 'package:windows_plus/window_widget.dart';
import 'package:windows_plus/windows_plus.dart';

void main() {
  runApp(MaterialApp(
    title: 'windows_plus 自定义窗口',
    debugShowCheckedModeBanner: false,
    color: Colors.transparent,
    theme: ThemeData(
      colorSchemeSeed: Colors.blue,
      useMaterial3: true,
      scaffoldBackgroundColor: Colors.transparent,
    ),
    home: const WindowWidget(
      title: 'windows_plus 自定义窗口',
      width: 450,
      height: 700,
      minWidth: 450,
      minHeight: 380,
      topMost: kDebugMode,
      child: Home(),
    ),
  ));
}

class Home extends StatefulWidget {
  const Home({super.key});

  @override
  State<Home> createState() => _HomeState();
}

class _HomeState extends State<Home> {
  WebViewController? _controller;
  Object? _error;

  @override
  void initState() {
    super.initState();
    _createController();
  }

  Future<void> _createController() async {
    try {
      final WebViewController controller = await WebViewController.create();
      if (!mounted) {
        unawaited(controller.dispose());
        return;
      }
      // 手机端模拟
      controller.setUserAgent(
          "Mozilla/5.0 (Linux; Android; Android 12; Pixel 5) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/122.0.0.0 Mobile Safari/537.36");

      // controller.setResponseObserving(true);
      // controller.responses.listen((event) {
      // String? type = event.headers['Content-Type'];
      // if (type != null && type.contains('image')) {
      //   debugPrint('图片:${event.url}');
      // }
      // });

      controller.navigate("http://example.com");
      setState(() => _controller = controller);
    } catch (error) {
      if (!mounted) {
        return;
      }
      setState(() => _error = error);
    }
  }

  @override
  void dispose() {
    _controller?.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final WebViewController? controller = _controller;
    if (controller == null) {
      return Center(
        child: _error == null
            ? const CircularProgressIndicator()
            : Text('WebView 创建失败：$_error'),
      );
    }
    return WebviewWidget(controller: controller);
  }
}
