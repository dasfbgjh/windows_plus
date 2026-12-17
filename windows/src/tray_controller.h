#ifndef FLUTTER_PLUGIN_WINDOWS_PLUS_TRAY_CONTROLLER_H_
#define FLUTTER_PLUGIN_WINDOWS_PLUS_TRAY_CONTROLLER_H_

#include <flutter/binary_messenger.h>
#include <flutter/encodable_value.h>
#include <flutter/event_channel.h>
#include <flutter/event_sink.h>
#include <flutter/method_call.h>
#include <flutter/method_channel.h>
#include <flutter/method_result.h>
#include <flutter/plugin_registrar_windows.h>
#include <windows.h>

#include <memory>
#include <string>
#include <vector>

#include "tray_icon.h"

namespace windows_plus {

// 系统托盘控制器：把 TrayIcon 的能力通过 MethodChannel / EventChannel
// 暴露给 Dart 侧。托盘在进程内是单例，创建后由本对象持有。
class TrayController : public flutter::Plugin {
public:
    static void RegisterWithRegistrar( flutter::PluginRegistrarWindows *registrar );

    explicit TrayController( flutter::PluginRegistrarWindows *registrar );
    ~TrayController() override;

    TrayController( const TrayController & ) = delete;
    TrayController &operator=( const TrayController & ) = delete;
    TrayController( TrayController && ) = delete;
    TrayController &operator=( TrayController && ) = delete;

private:
    void HandleMethodCall(
        const flutter::MethodCall<flutter::EncodableValue> &call,
        std::unique_ptr<flutter::MethodResult<flutter::EncodableValue>> result );

    // 按 Dart 参数加载图标：优先使用内存数据，其次文件路径，
    // 两者都为空时返回系统默认图标。
    // 返回值由调用方负责释放（默认图标为共享资源，不可销毁）
    HICON LoadIconFromArgs( const flutter::EncodableMap &args,
                            bool *owned ) const;
    // 释放当前持有的托盘图标
    void ReleaseIcon();

    // 把 Dart 传入的菜单列表解析为原生菜单项
    std::vector<TrayIcon::MenuItem> ParseMenuItems(
        const flutter::EncodableList &items ) const;

    void EmitEvent( const char *type, const std::string &item_id );

    flutter::PluginRegistrarWindows *registrar_ = nullptr;

    std::unique_ptr<flutter::MethodChannel<flutter::EncodableValue>> channel_;
    std::unique_ptr<flutter::EventChannel<flutter::EncodableValue>> event_channel_;
    std::unique_ptr<flutter::EventSink<flutter::EncodableValue>> sink_;

    std::unique_ptr<TrayIcon> tray_;
    HICON icon_ = nullptr;
    bool icon_owned_ = false;
};

} // namespace windows_plus

#endif // FLUTTER_PLUGIN_WINDOWS_PLUS_TRAY_CONTROLLER_H_