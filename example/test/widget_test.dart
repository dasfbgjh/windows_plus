import 'package:flutter_test/flutter_test.dart';

import 'package:windows_plus_example/main.dart';

void main() {
  testWidgets('演示应用展示四个功能标签', (WidgetTester tester) async {
    await tester.pumpWidget(const DemoApp());
    // WebviewWidget 每帧都会同步占位区域，pumpAndSettle 无法收敛，这里只推进一帧
    await tester.pump();

    expect(find.text('窗口控制'), findsOneWidget);
    expect(find.text('系统能力'), findsOneWidget);
    expect(find.text('系统托盘'), findsOneWidget);
    expect(find.text('WebView'), findsOneWidget);
  });
}
