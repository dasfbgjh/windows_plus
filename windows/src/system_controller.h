#ifndef FLUTTER_PLUGIN_WINDOWS_PLUS_SYSTEM_CONTROLLER_H_
#define FLUTTER_PLUGIN_WINDOWS_PLUS_SYSTEM_CONTROLLER_H_

#include <flutter/binary_messenger.h>
#include <flutter/encodable_value.h>
#include <flutter/method_call.h>
#include <flutter/method_channel.h>
#include <flutter/method_result.h>
#include <flutter/plugin_registrar_windows.h>
#include <windows.h>

#include <memory>
#include <string>
#include <vector>

namespace windows_plus {

// 系统能力控制器：把文件 / 文件夹选择对话框与系统已知目录查询
// 通过 MethodChannel 暴露给 Dart 侧。
class SystemController : public flutter::Plugin {
public:
    static void RegisterWithRegistrar( flutter::PluginRegistrarWindows *registrar );

    explicit SystemController( flutter::PluginRegistrarWindows *registrar );
    ~SystemController() override;

    SystemController( const SystemController & ) = delete;
    SystemController &operator=( const SystemController & ) = delete;
    SystemController( SystemController && ) = delete;
    SystemController &operator=( SystemController && ) = delete;

private:
    void HandleMethodCall(
        const flutter::MethodCall<flutter::EncodableValue> &call,
        std::unique_ptr<flutter::MethodResult<flutter::EncodableValue>> result );

    // 对话框父窗口：取 Flutter 视图所在的顶层窗口，取不到时返回 nullptr
    HWND OwnerHwnd() const;

    flutter::PluginRegistrarWindows *registrar_ = nullptr;

    std::unique_ptr<flutter::MethodChannel<flutter::EncodableValue>> channel_;
};

} // namespace windows_plus

#endif // FLUTTER_PLUGIN_WINDOWS_PLUS_SYSTEM_CONTROLLER_H_