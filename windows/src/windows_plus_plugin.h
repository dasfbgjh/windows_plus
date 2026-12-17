#ifndef FLUTTER_PLUGIN_WINDOWS_PLUS_PLUGIN_H_
#define FLUTTER_PLUGIN_WINDOWS_PLUS_PLUGIN_H_

#include <flutter/method_channel.h>
#include <flutter/plugin_registrar_windows.h>

#include <memory>

namespace windows_plus {

class WindowsPlusPlugin : public flutter::Plugin {
 public:
  static void RegisterWithRegistrar(flutter::PluginRegistrarWindows *registrar);

  WindowsPlusPlugin();

  virtual ~WindowsPlusPlugin();

  // Disallow copy and assign.
  WindowsPlusPlugin(const WindowsPlusPlugin&) = delete;
  WindowsPlusPlugin& operator=(const WindowsPlusPlugin&) = delete;

  // Called when a method is called on this plugin's channel from Dart.
  void HandleMethodCall(
      const flutter::MethodCall<flutter::EncodableValue> &method_call,
      std::unique_ptr<flutter::MethodResult<flutter::EncodableValue>> result);
};

}  // namespace windows_plus

#endif  // FLUTTER_PLUGIN_WINDOWS_PLUS_PLUGIN_H_
