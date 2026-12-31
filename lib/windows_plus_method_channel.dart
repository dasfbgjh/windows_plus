import 'package:flutter/foundation.dart';
import 'package:flutter/services.dart';

import 'windows_plus_platform_interface.dart';

/// An implementation of [WindowsPlusPlatform] that uses method channels.
class MethodChannelWindowsPlus extends WindowsPlusPlatform {
  /// The method channel used to interact with the native platform.
  @visibleForTesting
  final methodChannel = const MethodChannel('windows_plus');

  @override
  Future<String?> getPlatformVersion() async {
    final version =
        await methodChannel.invokeMethod<String>('getPlatformVersion');
    return version;
  }
}
