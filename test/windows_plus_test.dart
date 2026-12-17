import 'package:flutter_test/flutter_test.dart';
import 'package:windows_plus/windows_plus.dart';
import 'package:windows_plus/windows_plus_platform_interface.dart';
import 'package:windows_plus/windows_plus_method_channel.dart';
import 'package:plugin_platform_interface/plugin_platform_interface.dart';

class MockWindowsPlusPlatform
    with MockPlatformInterfaceMixin
    implements WindowsPlusPlatform {

  @override
  Future<String?> getPlatformVersion() => Future.value('42');
}

void main() {
  final WindowsPlusPlatform initialPlatform = WindowsPlusPlatform.instance;

  test('$MethodChannelWindowsPlus is the default instance', () {
    expect(initialPlatform, isInstanceOf<MethodChannelWindowsPlus>());
  });

  test('getPlatformVersion', () async {
    WindowsPlus windowsPlusPlugin = WindowsPlus();
    MockWindowsPlusPlatform fakePlatform = MockWindowsPlusPlatform();
    WindowsPlusPlatform.instance = fakePlatform;

    expect(await windowsPlusPlugin.getPlatformVersion(), '42');
  });
}
