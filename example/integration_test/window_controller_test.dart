import 'package:flutter/material.dart';
import 'package:flutter/services.dart' show PlatformException;
import 'package:flutter_test/flutter_test.dart';
import 'package:integration_test/integration_test.dart';
import 'package:windows_plus/windows_plus.dart';

/// WindowController 的集成测试示例。
///
/// 在 Windows 桌面端运行：
///   flutter test integration_test -d windows
void main() {
  IntegrationTestWidgetsFlutterBinding.ensureInitialized();

  testWidgets('查询窗口基本信息', (WidgetTester tester) async {
    final int hwnd = await WindowController.getHwnd();
    expect(hwnd, greaterThan(0));

    final bool isChild = await WindowController.isChild();
    expect(isChild, isFalse);

    final double dpiScale = await WindowController.getDpiScale();
    expect(dpiScale, greaterThan(0));

    final Size size = await WindowController.getSize();
    expect(size.width, greaterThan(0));
    expect(size.height, greaterThan(0));

    final Size clientSize = await WindowController.getClientSize();
    expect(clientSize.width, greaterThan(0));
    expect(clientSize.height, greaterThan(0));

    // 窗口的显示由引擎首帧回调触发，测试开始时可能尚未显示，先推进若干帧
    bool visible = await WindowController.isVisible();
    for (int i = 0; i < 20 && !visible; i++) {
      await tester.pump(const Duration(milliseconds: 100));
      visible = await WindowController.isVisible();
    }
    expect(visible, isTrue);
  });

  testWidgets('标题读写往返', (WidgetTester tester) async {
    final String original = await WindowController.getTitle();

    await WindowController.setTitle('windows_plus 测试');
    expect(await WindowController.getTitle(), 'windows_plus 测试');

    await WindowController.setTitle(original);
    expect(await WindowController.getTitle(), original);
  });

  testWidgets('不透明度读写往返', (WidgetTester tester) async {
    final int original = await WindowController.getOpacity();

    await WindowController.setOpacity(200);
    expect(await WindowController.getOpacity(), 200);

    await WindowController.setOpacity(original);
    expect(await WindowController.getOpacity(), original);
  });

  testWidgets('尺寸与位置可设置', (WidgetTester tester) async {
    final Size originalSize = await WindowController.getSize();
    final Offset originalPosition = await WindowController.getPosition();

    await WindowController.setSize(800, 600);
    final Size size = await WindowController.getSize();
    expect(size.width.round(), 800);
    expect(size.height.round(), 600);

    await WindowController.setPosition(120, 90);
    final Offset position = await WindowController.getPosition();
    expect(position.dx.round(), 120);
    expect(position.dy.round(), 90);

    await WindowController.setSize(
      originalSize.width.round(),
      originalSize.height.round(),
    );
    await WindowController.setPosition(
      originalPosition.dx.round(),
      originalPosition.dy.round(),
    );
  });

  testWidgets('裁剪区域与圆角设置', (WidgetTester tester) async {
    await WindowController.setBorderRadius(12);

    final Size clientSize = await WindowController.getClientSize();
    await WindowController.setWindowRgn(
      WindowRegion.roundRect(
        x: 0,
        y: 0,
        w: clientSize.width.round(),
        h: clientSize.height.round(),
        rx: 24,
        ry: 24,
      ),
    );

    await WindowController.setWindowRgn(null);
    await WindowController.setBorderRadius(0);
  });

  testWidgets('样式开关读写往返', (WidgetTester tester) async {
    final Map<String, bool> flags = await WindowController.getStyleFlags();
    expect(flags, contains('noBorder'));
    expect(flags, contains('resizable'));

    final bool resizable = flags['resizable'] ?? true;
    await WindowController.setResizable(!resizable);
    expect((await WindowController.getStyleFlags())['resizable'], !resizable);
    await WindowController.setResizable(resizable);
    expect((await WindowController.getStyleFlags())['resizable'], resizable);

    final bool clipChildren = flags['clipChildren'] ?? true;
    await WindowController.setClipChildren(!clipChildren);
    expect(
      (await WindowController.getStyleFlags())['clipChildren'],
      !clipChildren,
    );
    await WindowController.setClipChildren(clipChildren);
    expect(
        (await WindowController.getStyleFlags())['clipChildren'], clipChildren);

    await WindowController.setCursor(WindowCursor.hand);
    expect((await WindowController.getStyleFlags())['cursor'], isTrue);
    await WindowController.setCursor(WindowCursor.arrow);
  });

  testWidgets('WebView 创建、导航与销毁', (WidgetTester tester) async {
    final WebViewController controller = await WebViewController.create(
      config: const WebViewConfig(
        initialUrl: 'about:blank',
        consoleEnabled: false,
      ),
      x: 0,
      y: 0,
      width: 400,
      height: 300,
    );
    expect(controller.id, greaterThan(0));

    final String version = await controller.getBrowserVersion();
    expect(version, isNotEmpty);

    expect(await controller.isVisible(), isTrue);
    await controller.setVisible(false);
    expect(await controller.isVisible(), isFalse);
    await controller.setVisible(true);

    await controller.setZoomFactor(1.5);
    expect(await controller.getZoomFactor(), closeTo(1.5, 0.01));
    await controller.setZoomFactor(1.0);

    expect(await controller.navigate('about:blank'), isTrue);
    await tester.pump(const Duration(milliseconds: 300));
    expect(await controller.canGoBack(), isFalse);

    await controller.dispose();
  });

  testWidgets('错误消息可按 UTF-8 正确解码', (WidgetTester tester) async {
    // 错误消息中含中文，若原生侧按 GBK 编码窄字符串字面量，
    // StandardMessageCodec 解码时会抛出 FormatException 而不是 PlatformException。
    final WebViewController controller = await WebViewController.create();
    await controller.dispose();
    await expectLater(
      controller.setVisible(true),
      throwsA(isA<PlatformException>()),
    );
  });

  testWidgets('WebviewWidget 绑定控制器并随布局同步', (WidgetTester tester) async {
    // 示例页里手动创建的实例与控件实例同时存在，先验证多实例可共存
    final WebViewController manual = await WebViewController.create();
    expect(await manual.isVisible(), isTrue);

    final WebViewController bound = await WebViewController.create(
      config: const WebViewConfig(initialUrl: 'about:blank'),
    );

    Widget host({required double width, required double height}) {
      return MaterialApp(
        home: Scaffold(
          body: Center(
            child: SizedBox(
              width: width,
              height: height,
              child: WebviewWidget(controller: bound),
            ),
          ),
        ),
      );
    }

    await tester.pumpWidget(host(width: 400, height: 200));
    await tester.pump(const Duration(milliseconds: 200));
    expect(await bound.isVisible(), isTrue);

    await tester.pumpWidget(host(width: 500, height: 300));
    await tester.pump(const Duration(milliseconds: 200));
    expect(await bound.isVisible(), isTrue);

    // 控件自身不持有实例，卸载后实例仍然存在
    await tester.pumpWidget(const SizedBox());
    await tester.pump(const Duration(milliseconds: 300));
    expect(await bound.isVisible(), isTrue);

    await bound.dispose();
    await expectLater(
      bound.isVisible(),
      throwsA(isA<PlatformException>()),
    );

    await manual.dispose();
  });
}
