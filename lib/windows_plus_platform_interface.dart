import 'package:plugin_platform_interface/plugin_platform_interface.dart';

import 'windows_plus_method_channel.dart';

abstract class WindowsPlusPlatform extends PlatformInterface {
  /// Constructs a WindowsPlusPlatform.
  WindowsPlusPlatform() : super(token: _token);

  static final Object _token = Object();

  static WindowsPlusPlatform _instance = MethodChannelWindowsPlus();

  /// The default instance of [WindowsPlusPlatform] to use.
  ///
  /// Defaults to [MethodChannelWindowsPlus].
  static WindowsPlusPlatform get instance => _instance;

  /// Platform-specific implementations should set this with their own
  /// platform-specific class that extends [WindowsPlusPlatform] when
  /// they register themselves.
  static set instance(WindowsPlusPlatform instance) {
    PlatformInterface.verifyToken(instance, _token);
    _instance = instance;
  }

  Future<String?> getPlatformVersion() {
    throw UnimplementedError('platformVersion() has not been implemented.');
  }
}
