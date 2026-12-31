import 'windows_plus_platform_interface.dart';

export 'system_controller.dart';
export 'tray_controller.dart';
export 'webview_controller.dart';
export 'webview_widget.dart';
export 'window_controller.dart';
export 'window_widget.dart';

class WindowsPlus {
  Future<String?> getPlatformVersion() {
    return WindowsPlusPlatform.instance.getPlatformVersion();
  }
}
