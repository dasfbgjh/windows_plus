import 'package:flutter/material.dart';

/// 带标题的功能区块，示例页里的每一组能力演示都放在这层壳里
class DemoSection extends StatelessWidget {
  const DemoSection({
    super.key,
    required this.title,
    this.subtitle,
    required this.children,
  });

  final String title;
  final String? subtitle;
  final List<Widget> children;

  @override
  Widget build(BuildContext context) {
    final ThemeData theme = Theme.of(context);
    return Container(
      margin: const EdgeInsets.only(bottom: 10),
      padding: const EdgeInsets.fromLTRB(12, 10, 12, 12),
      decoration: BoxDecoration(
        color: Colors.white,
        borderRadius: BorderRadius.circular(10),
        border: Border.all(color: Colors.black12),
      ),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: <Widget>[
          Row(
            children: <Widget>[
              Text(
                title,
                style: theme.textTheme.titleSmall?.copyWith(
                  fontWeight: FontWeight.w600,
                ),
              ),
              if (subtitle != null) ...<Widget>[
                const SizedBox(width: 8),
                Flexible(
                  child: Text(
                    subtitle!,
                    overflow: TextOverflow.ellipsis,
                    style: theme.textTheme.bodySmall?.copyWith(
                      color: Colors.black45,
                    ),
                  ),
                ),
              ],
            ],
          ),
          const SizedBox(height: 8),
          Wrap(
            spacing: 8,
            runSpacing: 8,
            crossAxisAlignment: WrapCrossAlignment.center,
            children: children,
          ),
        ],
      ),
    );
  }
}

/// 统一的演示按钮
class DemoAction extends StatelessWidget {
  const DemoAction({
    super.key,
    required this.label,
    this.icon,
    this.onPressed,
  });

  final String label;
  final IconData? icon;
  final Future<void> Function()? onPressed;

  @override
  Widget build(BuildContext context) {
    final VoidCallback? handler = onPressed == null ? null : () => onPressed!();
    final ButtonStyle style = FilledButton.styleFrom(
      padding: const EdgeInsets.symmetric(horizontal: 10),
      textStyle: const TextStyle(fontSize: 12),
      minimumSize: const Size(0, 32),
      tapTargetSize: MaterialTapTargetSize.shrinkWrap,
    );
    if (icon == null) {
      return FilledButton.tonal(
        onPressed: handler,
        style: style,
        child: Text(label),
      );
    }
    return FilledButton.tonalIcon(
      onPressed: handler,
      style: style,
      icon: Icon(icon, size: 16),
      label: Text(label),
    );
  }
}

/// 布尔开关行，配合 [DemoSection] 的 Wrap 使用
class DemoSwitch extends StatelessWidget {
  const DemoSwitch({
    super.key,
    required this.label,
    required this.value,
    this.onChanged,
  });

  final String label;
  final bool value;
  final ValueChanged<bool>? onChanged;

  @override
  Widget build(BuildContext context) {
    return Row(
      mainAxisSize: MainAxisSize.min,
      children: <Widget>[
        SizedBox(
          height: 26,
          child: Switch(
            value: value,
            onChanged: onChanged,
            materialTapTargetSize: MaterialTapTargetSize.shrinkWrap,
          ),
        ),
        const SizedBox(width: 4),
        Text(label, style: const TextStyle(fontSize: 12)),
      ],
    );
  }
}

/// 键值信息列表
class DemoInfo extends StatelessWidget {
  const DemoInfo({super.key, required this.entries});

  final Map<String, String> entries;

  @override
  Widget build(BuildContext context) {
    return Column(
      crossAxisAlignment: CrossAxisAlignment.start,
      children: entries.entries
          .map((MapEntry<String, String> entry) => Padding(
                padding: const EdgeInsets.symmetric(vertical: 1),
                child: Row(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: <Widget>[
                    SizedBox(
                      width: 108,
                      child: Text(
                        entry.key,
                        style: const TextStyle(
                          fontSize: 11,
                          color: Colors.black54,
                        ),
                      ),
                    ),
                    Expanded(
                      child: SelectableText(
                        entry.value,
                        style: const TextStyle(
                          fontSize: 11,
                          fontFamily: 'Consolas',
                        ),
                      ),
                    ),
                  ],
                ),
              ))
          .toList(),
    );
  }
}

/// 演示页外壳：内容区可滚动，输出面板固定在页面底部始终可见
class DemoPage extends StatelessWidget {
  const DemoPage({
    super.key,
    required this.children,
    required this.logLines,
    this.onClearLog,
  });

  final List<Widget> children;
  final List<String> logLines;
  final VoidCallback? onClearLog;

  @override
  Widget build(BuildContext context) {
    return Column(
      children: <Widget>[
        Expanded(
          child: SingleChildScrollView(
            child: Padding(
              padding: const EdgeInsets.only(right: 12),
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.stretch,
                children: children,
              ),
            ),
          ),
        ),
        DemoLog(lines: logLines, onClear: onClearLog),
      ],
    );
  }
}

/// 输出面板，日志倒序显示，最新一条在最上面
class DemoLog extends StatelessWidget {
  const DemoLog({
    super.key,
    this.title = '输出',
    required this.lines,
    this.height = 150,
    this.onClear,
  });

  final String title;
  final List<String> lines;
  final double height;
  final VoidCallback? onClear;

  @override
  Widget build(BuildContext context) {
    return Container(
      decoration: BoxDecoration(
        color: const Color(0xFFF5F6F8),
        borderRadius: BorderRadius.circular(8),
        border: Border.all(color: Colors.black12),
      ),
      margin: const EdgeInsets.only(top: 10),
      child: Column(
        children: <Widget>[
          Padding(
            padding: const EdgeInsets.fromLTRB(10, 2, 4, 0),
            child: Row(
              children: <Widget>[
                Text(
                  title,
                  style: const TextStyle(
                    fontSize: 11,
                    fontWeight: FontWeight.w600,
                    color: Colors.black54,
                  ),
                ),
                const Spacer(),
                if (onClear != null)
                  TextButton(
                    onPressed: onClear,
                    style: TextButton.styleFrom(
                      minimumSize: const Size(0, 26),
                      padding: const EdgeInsets.symmetric(horizontal: 8),
                      textStyle: const TextStyle(fontSize: 11),
                    ),
                    child: const Text('清空'),
                  ),
              ],
            ),
          ),
          SizedBox(
            height: height,
            child: lines.isEmpty
                ? const Center(
                    child: Text(
                      '暂无输出',
                      style: TextStyle(fontSize: 11, color: Colors.black38),
                    ),
                  )
                : ListView.builder(
                    padding: const EdgeInsets.fromLTRB(10, 0, 10, 8),
                    itemCount: lines.length,
                    itemBuilder: (BuildContext context, int index) {
                      final String line = lines[lines.length - 1 - index];
                      return Text(
                        line,
                        style: const TextStyle(
                          fontSize: 11,
                          height: 1.5,
                          fontFamily: 'Consolas',
                        ),
                      );
                    },
                  ),
          ),
        ],
      ),
    );
  }
}

/// 给示例页提供统一格式的日志收集能力
mixin DemoLogMixin<T extends StatefulWidget> on State<T> {
  final List<String> logs = <String>[];

  void log(String message) {
    if (!mounted) {
      return;
    }
    final String time = DateTime.now().toIso8601String().substring(11, 19);
    setState(() {
      logs.add('$time  $message');
      if (logs.length > 300) {
        logs.removeAt(0);
      }
    });
  }

  void clearLogs() {
    if (!mounted) {
      return;
    }
    setState(logs.clear);
  }
}
