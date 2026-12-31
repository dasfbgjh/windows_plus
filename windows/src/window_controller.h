#ifndef FLUTTER_PLUGIN_WINDOWS_PLUS_WINDOW_CONTROLLER_H_
#define FLUTTER_PLUGIN_WINDOWS_PLUS_WINDOW_CONTROLLER_H_

#include <flutter/binary_messenger.h>
#include <flutter/encodable_value.h>
#include <flutter/method_call.h>
#include <flutter/method_channel.h>
#include <flutter/method_result.h>
#include <flutter/plugin_registrar_windows.h>
#include <windows.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace windows_plus {

// 窗口控制器：对 Flutter 已创建的顶层窗口提供一组 Win32 窗口操作能力，
// 并通过 MethodChannel 暴露给 Dart 侧调用。
//
// 坐标与尺寸均使用逻辑像素（DIP），与 Flutter 的坐标系一致，
// 内部按窗口所在显示器的 DPI 自动换算为物理像素。
class WindowController : public flutter::Plugin {
public:
    static void RegisterWithRegistrar( flutter::PluginRegistrarWindows *registrar );

    explicit WindowController( flutter::PluginRegistrarWindows *registrar );
    ~WindowController() override;

    WindowController( const WindowController & ) = delete;
    WindowController &operator=( const WindowController & ) = delete;
    WindowController( WindowController && ) = delete;
    WindowController &operator=( WindowController && ) = delete;

    // 由插件注册的顶层窗口消息代理调用。
    // 返回 std::nullopt 表示未处理，继续走默认流程；
    // 返回 LRESULT 表示该消息已被处理，调用方应直接返回该值。
    std::optional<LRESULT> HandleWindowMessage( HWND hwnd,
                                                UINT message,
                                                WPARAM wparam,
                                                LPARAM lparam );

private:
    // 从注册器持有的 Flutter 视图句柄向上解析顶层窗口句柄
    void ResolveHwnd();

    void HandleMethodCall(
        const flutter::MethodCall<flutter::EncodableValue> &call,
        std::unique_ptr<flutter::MethodResult<flutter::EncodableValue>> result );

    // 创建裁剪区域，失败返回 nullptr
    void ApplyRegion( HRGN region, bool repaint );

    // 按 border_radius_ 更新圆角裁剪区域
    void UpdateRoundedRegion();

    // 逻辑像素 → 物理像素
    int Scale( int logical ) const;
    // 物理像素 → 逻辑像素
    int ScaleBack( int physical ) const;
    // 当前窗口所在显示器的 DPI
    UINT Dpi() const;
    // 当前缩放系数（Dpi / 96）
    double DpiScale() const;

    void SetClickThrough( bool enable );
    void SetSize( int width, int height, bool repaint );
    void SetClientSize( int width, int height );
    void SetPosition( int x, int y );
    void SetBounds( int x, int y, int width, int height, bool repaint );
    void Center();
    void SetTopMost( bool topMost );
    void SetFullscreen( bool fullscreen );
    void SetVisible( bool visible );
    void SetOpacity( int opacity );
    void BringToTop();
    void BringToBottom();
    void ToForeground();

    // ── 窗口样式 / 外观 ──

    // 修改窗口样式位并按需刷新非客户区
    void UpdateStyleBits( DWORD remove_bits, DWORD add_bits );
    void SetNoBorder( bool enable );
    void SetResizable( bool enable );
    void SetTitleBar( bool enable );
    void SetSystemMenu( bool enable );
    void SetMinButton( bool enable );
    void SetMaxButton( bool enable );
    void SetCloseButton( bool enable );
    void SetClipChildren( bool enable );
    void SetClipSiblings( bool enable );
    void SetTransparentBackground( bool enable );
    void SetShowInTaskbar( bool show );
    void SetWindowCursor( const std::string &cursor_name );
    // 从文件加载图标并应用到窗口；width/height 为 0 时使用图标自身尺寸
    bool SetIcon( const std::string &path, bool use_small_icon,
                  int width = 0, int height = 0 );
    // 从内存中的 .ico 数据加载图标并应用到窗口
    bool SetIconFromMemory( const std::vector<uint8_t> &data,
                            bool use_small_icon, int width = 0,
                            int height = 0 );
    // 把已加载的图标应用到窗口，成功后接管其所有权
    bool ApplyIcon( HICON icon, bool use_small_icon );

    // 汇总当前窗口样式开关，供 getStyleFlags 使用
    flutter::EncodableMap GetStyleFlags() const;

    flutter::PluginRegistrarWindows *registrar_ = nullptr;
    int window_proc_delegate_id_ = 0;

    HWND hwnd_ = nullptr;
    flutter::BinaryMessenger *messenger_ = nullptr;

    std::unique_ptr<flutter::MethodChannel<flutter::EncodableValue>> channel_;

    bool fullscreen_ = false;
    DWORD saved_style_ = 0;
    DWORD saved_ex_style_ = 0;
    RECT saved_rect_ = {};

    int min_width_ = 0;
    int min_height_ = 0;
    int max_width_ = 0;
    int max_height_ = 0;

    BYTE opacity_ = 255;
    bool click_through_ = false;
    int border_radius_ = 0;
    // 是否由 Dart 显式设置了裁剪区域（显式设置后不再自动套用圆角）
    bool explicit_region_ = false;

    // 无边框状态及进入无边框前保存的样式，用于还原
    bool no_border_ = false;
    DWORD borderless_style_ = 0;
    DWORD borderless_ex_style_ = 0;
    // 关闭按钮是否可用（Win32 无法单独隐藏关闭按钮，用系统菜单置灰 + 拦截 SC_CLOSE）
    bool close_button_enabled_ = true;
    bool transparent_background_ = false;
    HCURSOR cursor_ = nullptr;
    HICON big_icon_ = nullptr;
    HICON small_icon_ = nullptr;
};

} // namespace windows_plus

#endif // FLUTTER_PLUGIN_WINDOWS_PLUS_WINDOW_CONTROLLER_H_