import 'package:flutter/material.dart';
import 'package:windows_plus/window_widget.dart';

import 'pages/system_page.dart';
import 'pages/tray_page.dart';
import 'pages/webview_page.dart';
import 'pages/window_page.dart';

void main() {
  runApp(const DemoApp());
}

/// windows_plus 全功能演示应用
///
/// 窗口本身由 `WindowWidget` 接管：无边框、圆角、可拖拽缩放，
/// 内部用四个标签页分别演示窗口、系统能力、托盘与 WebView。
class DemoApp extends StatelessWidget {
  const DemoApp({super.key});

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'windows_plus 功能演示',
      debugShowCheckedModeBanner: false,
      color: Colors.transparent,
      theme: ThemeData(
        colorSchemeSeed: Colors.blue,
        useMaterial3: true,
        scaffoldBackgroundColor: Colors.transparent,
        visualDensity: VisualDensity.compact,
      ),
      home: const WindowWidget(
        title: 'windows_plus 功能演示',
        subTitle: '窗口 · 系统能力 · 托盘 · WebView',
        width: 980,
        height: 720,
        minWidth: 720,
        minHeight: 520,
        cornerRadius: 10,
        child: DemoHome(),
      ),
    );
  }
}

class DemoHome extends StatefulWidget {
  const DemoHome({super.key});

  @override
  State<DemoHome> createState() => _DemoHomeState();
}

class _DemoHomeState extends State<DemoHome> {
  int _index = 0;

  static const List<String> _tabs = <String>[
    '窗口控制',
    '系统能力',
    '系统托盘',
    'WebView',
  ];

  @override
  Widget build(BuildContext context) {
    return Column(
      children: <Widget>[
        Padding(
          padding: const EdgeInsets.fromLTRB(12, 8, 12, 4),
          child: Row(
            children: <Widget>[
              for (int i = 0; i < _tabs.length; i++)
                _TabChip(
                  label: _tabs[i],
                  selected: _index == i,
                  onTap: () => setState(() => _index = i),
                ),
            ],
          ),
        ),
        Expanded(
          child: Padding(
            padding: const EdgeInsets.fromLTRB(12, 4, 12, 12),
            child: IndexedStack(
              index: _index,
              children: <Widget>[
                const WindowPage(),
                const SystemPage(),
                const TrayPage(),
                // WebView 是独立的原生子窗口，切换标签时靠 visible 隐藏
                WebViewPage(active: _index == 3),
              ],
            ),
          ),
        ),
      ],
    );
  }
}

class _TabChip extends StatelessWidget {
  const _TabChip({
    required this.label,
    required this.selected,
    required this.onTap,
  });

  final String label;
  final bool selected;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    final ColorScheme scheme = Theme.of(context).colorScheme;
    return Padding(
      padding: const EdgeInsets.only(right: 6),
      child: Material(
        color: selected ? scheme.primary : Colors.white,
        borderRadius: BorderRadius.circular(8),
        child: InkWell(
          borderRadius: BorderRadius.circular(8),
          onTap: onTap,
          child: Container(
            padding: const EdgeInsets.symmetric(horizontal: 14, vertical: 7),
            decoration: BoxDecoration(
              borderRadius: BorderRadius.circular(8),
              border: Border.all(
                color: selected ? scheme.primary : Colors.black12,
              ),
            ),
            child: Text(
              label,
              style: TextStyle(
                fontSize: 12,
                fontWeight: FontWeight.w600,
                color: selected ? Colors.white : Colors.black87,
              ),
            ),
          ),
        ),
      ),
    );
  }
}
