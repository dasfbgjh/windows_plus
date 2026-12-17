#include "include/windows_plus/windows_plus_plugin_c_api.h"

#include <flutter/plugin_registrar_windows.h>

#include "windows_plus_plugin.h"

void WindowsPlusPluginCApiRegisterWithRegistrar(
    FlutterDesktopPluginRegistrarRef registrar) {
  windows_plus::WindowsPlusPlugin::RegisterWithRegistrar(
      flutter::PluginRegistrarManager::GetInstance()
          ->GetRegistrar<flutter::PluginRegistrarWindows>(registrar));
}
