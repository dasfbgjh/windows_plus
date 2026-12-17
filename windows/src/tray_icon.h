#ifndef FLUTTER_PLUGIN_WINDOWS_PLUS_TRAY_ICON_H_
#define FLUTTER_PLUGIN_WINDOWS_PLUS_TRAY_ICON_H_

#include <windows.h>
#include <shellapi.h>

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace windows_plus {

// 系统托盘图标：对 Win32 Shell_NotifyIcon 的薄封装。
//
// 每个实例都会创建一个仅用于接收托盘消息的隐藏窗口，
// 因此不依赖调用方的窗口句柄，也不受其销毁时机影响。
class TrayIcon {
public:
    using Callback = std::function<void()>;
    // 菜单项被选中时回调，参数为该菜单项注册的 ID
    using MenuCallback = std::function<void( const std::string &item_id )>;

    struct MenuItem {
        std::string id;
        std::string text;
        bool separator = false;
        bool disabled = false;
        bool checked = false;
        bool bold = false;
        bool radio_check = false;
        bool bar_break = false;
        std::vector<MenuItem> children;
    };

    struct Config {
        HICON icon = nullptr;
        std::string tip;
        bool show_on_create = true;
    };

    TrayIcon();
    ~TrayIcon();

    TrayIcon( const TrayIcon & ) = delete;
    TrayIcon &operator=( const TrayIcon & ) = delete;
    TrayIcon( TrayIcon && ) = delete;
    TrayIcon &operator=( TrayIcon && ) = delete;

    // 创建托盘图标；已创建时返回 false
    bool Create( const Config &config );
    void Destroy();

    void Show();
    void Hide();
    bool IsVisible() const;

    void SetIcon( HICON icon );
    void SetTip( const std::string &tip );

    void SetOnClick( Callback callback );
    void SetOnDoubleClick( Callback callback );
    void SetOnRightClick( Callback callback );

    // 重建右键菜单；on_select 为空时右键点击会直接弹出菜单
    void SetMenuItems( const std::vector<MenuItem> &items,
                       MenuCallback on_select );
    void ShowContextMenu();

private:
    static LRESULT CALLBACK MessageWndProc( HWND hwnd, UINT message,
                                            WPARAM wparam, LPARAM lparam );

    bool CreateMessageWindow();
    void Notify( DWORD action );
    void RebuildMenu();
    void BuildMenu( HMENU parent, const std::vector<MenuItem> &items,
                    UINT_PTR &next_id );

    HWND msg_hwnd_ = nullptr;
    HINSTANCE instance_ = nullptr;
    UINT message_id_ = 0;
    NOTIFYICONDATAW nid_ = {};
    bool visible_ = false;
    bool created_ = false;

    Callback on_click_;
    Callback on_double_click_;
    Callback on_right_click_;
    std::vector<MenuItem> menu_items_;
    MenuCallback on_menu_select_;
    HMENU menu_ = nullptr;
    std::unordered_map<UINT_PTR, std::string> command_ids_;
};

} // namespace windows_plus

#endif // FLUTTER_PLUGIN_WINDOWS_PLUS_TRAY_ICON_H_