#include "tray_icon.h"

namespace windows_plus {

namespace {

// 托盘回调消息 ID 与消息窗口类名在进程内共享，
// 多个托盘实例共用同一个隐藏窗口类。
UINT g_tray_callback_message = 0;
int g_class_ref_count = 0;
const wchar_t *kMessageWindowClass = L"WindowsPlusTrayIconWnd";

std::wstring WideFromUtf8( const std::string &text ) {
    if ( text.empty() ) {
        return {};
    }
    int length = MultiByteToWideChar( CP_UTF8, 0, text.c_str(),
                                      static_cast<int>( text.size() ), nullptr, 0 );
    if ( length <= 0 ) {
        return {};
    }
    std::wstring result( static_cast<size_t>( length ), L'\0' );
    MultiByteToWideChar( CP_UTF8, 0, text.c_str(), static_cast<int>( text.size() ),
                         result.data(), length );
    return result;
}

} // namespace

TrayIcon::TrayIcon() {
    instance_ = GetModuleHandleW( nullptr );
    if ( g_tray_callback_message == 0 ) {
        g_tray_callback_message = RegisterWindowMessageW( L"WindowsPlusTrayIcon" );
    }
}

TrayIcon::~TrayIcon() {
    Destroy();
}

bool TrayIcon::CreateMessageWindow() {
    if ( g_class_ref_count == 0 ) {
        WNDCLASSEXW wc = { sizeof( wc ) };
        wc.lpfnWndProc = MessageWndProc;
        wc.hInstance = instance_;
        wc.lpszClassName = kMessageWindowClass;
        RegisterClassExW( &wc );
    }
    ++g_class_ref_count;

    msg_hwnd_ = CreateWindowExW( 0, kMessageWindowClass, L"", 0, 0, 0, 0, 0,
                                 HWND_MESSAGE, nullptr, instance_, this );
    if ( !msg_hwnd_ ) {
        --g_class_ref_count;
        return false;
    }
    return true;
}

bool TrayIcon::Create( const Config &config ) {
    if ( created_ ) {
        return false;
    }
    if ( !CreateMessageWindow() ) {
        return false;
    }

    message_id_ = g_tray_callback_message;

    nid_ = {};
    nid_.cbSize = sizeof( NOTIFYICONDATAW );
    nid_.hWnd = msg_hwnd_;
    nid_.uID = 1;
    nid_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid_.uCallbackMessage = message_id_;
    nid_.hIcon = config.icon;

    if ( !config.tip.empty() ) {
        const std::wstring wide_tip = WideFromUtf8( config.tip );
        wcsncpy_s( nid_.szTip, _TRUNCATE, wide_tip.c_str(), wide_tip.size() );
    }

    if ( config.show_on_create ) {
        Notify( NIM_ADD );
        visible_ = true;
    }

    created_ = true;
    return true;
}

void TrayIcon::Destroy() {
    if ( !created_ ) {
        return;
    }

    if ( visible_ ) {
        Notify( NIM_DELETE );
        visible_ = false;
    }

    if ( msg_hwnd_ ) {
        DestroyWindow( msg_hwnd_ );
        msg_hwnd_ = nullptr;
        --g_class_ref_count;
    }

    if ( menu_ ) {
        DestroyMenu( menu_ );
        menu_ = nullptr;
    }

    command_ids_.clear();
    menu_items_.clear();
    on_menu_select_ = nullptr;
    created_ = false;
}

void TrayIcon::Notify( DWORD action ) {
    Shell_NotifyIconW( action, &nid_ );
}

void TrayIcon::Show() {
    if ( !created_ || visible_ ) {
        return;
    }
    Notify( NIM_ADD );
    visible_ = true;
}

void TrayIcon::Hide() {
    if ( !created_ || !visible_ ) {
        return;
    }
    Notify( NIM_DELETE );
    visible_ = false;
}

bool TrayIcon::IsVisible() const {
    return visible_;
}

void TrayIcon::SetIcon( HICON icon ) {
    if ( !created_ ) {
        return;
    }
    nid_.hIcon = icon;
    if ( visible_ ) {
        nid_.uFlags = NIF_ICON;
        Notify( NIM_MODIFY );
    }
}

void TrayIcon::SetTip( const std::string &tip ) {
    if ( !created_ ) {
        return;
    }
    const std::wstring wide_tip = WideFromUtf8( tip );
    wcsncpy_s( nid_.szTip, _TRUNCATE, wide_tip.c_str(), wide_tip.size() );
    if ( visible_ ) {
        nid_.uFlags = NIF_TIP;
        Notify( NIM_MODIFY );
    }
}

void TrayIcon::SetOnClick( Callback callback ) {
    on_click_ = std::move( callback );
}

void TrayIcon::SetOnDoubleClick( Callback callback ) {
    on_double_click_ = std::move( callback );
}

void TrayIcon::SetOnRightClick( Callback callback ) {
    on_right_click_ = std::move( callback );
}

void TrayIcon::SetMenuItems( const std::vector<MenuItem> &items,
                             MenuCallback on_select ) {
    menu_items_ = items;
    on_menu_select_ = std::move( on_select );
    RebuildMenu();
}

void TrayIcon::BuildMenu( HMENU parent, const std::vector<MenuItem> &items,
                          UINT_PTR &next_id ) {
    for ( const auto &item : items ) {
        if ( item.separator ) {
            AppendMenuW( parent, MF_SEPARATOR, 0, nullptr );
            continue;
        }

        const std::wstring wide_text = WideFromUtf8( item.text );

        // 有子项时先构建子菜单，再以弹出菜单的形式挂到父菜单上
        if ( !item.children.empty() ) {
            HMENU sub = CreatePopupMenu();
            BuildMenu( sub, item.children, next_id );
            UINT flags = MF_POPUP;
            if ( item.disabled ) {
                flags |= MF_GRAYED;
            }
            if ( item.bar_break ) {
                flags |= MF_MENUBARBREAK;
            }
            AppendMenuW( parent, flags, reinterpret_cast<UINT_PTR>( sub ),
                         wide_text.c_str() );
            continue;
        }

        UINT flags = MF_STRING;
        if ( item.disabled ) {
            flags |= MF_GRAYED;
        }
        if ( item.checked ) {
            flags |= MF_CHECKED;
        }
        if ( item.bold ) {
            flags |= MF_DEFAULT;
        }
        if ( item.bar_break ) {
            flags |= MF_MENUBARBREAK;
        }

        const UINT_PTR command_id = next_id++;
        AppendMenuW( parent, flags, command_id, wide_text.c_str() );
        command_ids_[command_id] = item.id;

        if ( item.radio_check ) {
            MENUITEMINFOW info = {};
            info.cbSize = sizeof( info );
            info.fMask = MIIM_FTYPE;
            info.fType = MFT_RADIOCHECK;
            SetMenuItemInfoW( parent, static_cast<UINT>( command_id ), FALSE,
                              &info );
        }
    }
}

void TrayIcon::RebuildMenu() {
    if ( menu_ ) {
        DestroyMenu( menu_ );
        menu_ = nullptr;
    }
    command_ids_.clear();

    if ( menu_items_.empty() ) {
        return;
    }

    menu_ = CreatePopupMenu();
    UINT_PTR next_id = 1;
    BuildMenu( menu_, menu_items_, next_id );
}

void TrayIcon::ShowContextMenu() {
    if ( !menu_ || !msg_hwnd_ ) {
        return;
    }

    POINT cursor = {};
    GetCursorPos( &cursor );
    // 必须先置前台，否则点击菜单外部时菜单不会自动关闭
    SetForegroundWindow( msg_hwnd_ );
    TrackPopupMenu( menu_, TPM_RIGHTBUTTON, cursor.x, cursor.y, 0, msg_hwnd_,
                    nullptr );
    PostMessageW( msg_hwnd_, WM_NULL, 0, 0 );
}

LRESULT CALLBACK TrayIcon::MessageWndProc( HWND hwnd, UINT message, WPARAM wparam,
                                           LPARAM lparam ) {
    if ( message == WM_CREATE ) {
        auto *create = reinterpret_cast<CREATESTRUCTW *>( lparam );
        SetWindowLongPtrW( hwnd, GWLP_USERDATA,
                           reinterpret_cast<LONG_PTR>( create->lpCreateParams ) );
        return 0;
    }

    auto *self = reinterpret_cast<TrayIcon *>(
        GetWindowLongPtrW( hwnd, GWLP_USERDATA ) );
    if ( !self ) {
        return DefWindowProcW( hwnd, message, wparam, lparam );
    }

    if ( message == self->message_id_ ) {
        switch ( LOWORD( lparam ) ) {
        case WM_LBUTTONUP:
            if ( self->on_click_ ) {
                self->on_click_();
            }
            break;
        case WM_LBUTTONDBLCLK:
            if ( self->on_double_click_ ) {
                self->on_double_click_();
            }
            break;
        case WM_RBUTTONUP:
            if ( self->on_right_click_ ) {
                self->on_right_click_();
            } else {
                self->ShowContextMenu();
            }
            break;
        default:
            break;
        }
        return 0;
    }

    if ( message == WM_COMMAND ) {
        const UINT_PTR command_id = LOWORD( wparam );
        auto it = self->command_ids_.find( command_id );
        if ( it != self->command_ids_.end() && self->on_menu_select_ ) {
            self->on_menu_select_( it->second );
        }
        return 0;
    }

    return DefWindowProcW( hwnd, message, wparam, lparam );
}

} // namespace windows_plus