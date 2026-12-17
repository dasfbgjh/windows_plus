import 'windows_plus_platform_interface.dart';

export 'tray_controller.dart';
export 'webview_controller.dart';
export 'webview_widget.dart';
export 'window_controller.dart';

class WindowsPlus {
  Future<String?> getPlatformVersion() {
    return WindowsPlusPlatform.instance.getPlatformVersion();
  }
}
