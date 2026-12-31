#include "window_controller.h"
#include "utils.h"

#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace windows_plus {

namespace {

constexpr char kMethodChannelName[] = "widget_window";

// ── 裁剪区域构建（与 utils::createRgn 的 JSON 格式一致） ──────────

HRGN BuildRegion( const flutter::EncodableValue &value );

HRGN BuildRegionFromMap( const flutter::EncodableMap &map ) {
    const std::string type = GetStringArg( map, "type" );
    if ( type == "rect" ) {
        int x = GetIntArg( map, "x", 0 );
        int y = GetIntArg( map, "y", 0 );
        int w = GetIntArg( map, "w", 0 );
        int h = GetIntArg( map, "h", 0 );
        if ( w <= 0 || h <= 0 ) {
            return nullptr;
        }
        return CreateRectRgn( x, y, x + w, y + h );
    }
    if ( type == "roundRect" ) {
        int x = GetIntArg( map, "x", 0 );
        int y = GetIntArg( map, "y", 0 );
        int w = GetIntArg( map, "w", 0 );
        int h = GetIntArg( map, "h", 0 );
        int rx = GetIntArg( map, "rx", 0 );
        int ry = GetIntArg( map, "ry", 0 );
        if ( w <= 0 || h <= 0 ) {
            return nullptr;
        }
        return CreateRoundRectRgn( x, y, x + w, y + h, rx > 0 ? rx : 1,
                                   ry > 0 ? ry : 1 );
    }
    if ( type == "ellipse" ) {
        int x = GetIntArg( map, "x", 0 );
        int y = GetIntArg( map, "y", 0 );
        int w = GetIntArg( map, "w", 0 );
        int h = GetIntArg( map, "h", 0 );
        if ( w <= 0 || h <= 0 ) {
            return nullptr;
        }
        return CreateEllipticRgn( x, y, x + w, y + h );
    }
    if ( type == "polygon" ) {
        const auto *points_value = FindArg( map, "points" );
        if ( !points_value ) {
            return nullptr;
        }
        const auto *points_list =
            std::get_if<flutter::EncodableList>( points_value );
        if ( !points_list ) {
            return nullptr;
        }
        std::vector<POINT> points;
        points.reserve( points_list->size() );
        for ( const auto &item : *points_list ) {
            const auto *pair = std::get_if<flutter::EncodableList>( &item );
            if ( !pair || pair->size() < 2 ) {
                continue;
            }
            POINT point = { static_cast<LONG>( std::lround( AsDouble( pair->at( 0 ), 0 ) ) ),
                            static_cast<LONG>( std::lround( AsDouble( pair->at( 1 ), 0 ) ) ) };
            points.push_back( point );
        }
        if ( points.size() < 3 ) {
            return nullptr;
        }
        return CreatePolygonRgn( points.data(), static_cast<int>( points.size() ),
                                 WINDING );
    }
    if ( type == "combine" ) {
        const auto *regions_value = FindArg( map, "regions" );
        if ( !regions_value ) {
            return nullptr;
        }
        const auto *regions = std::get_if<flutter::EncodableList>( regions_value );
        if ( !regions ) {
            return nullptr;
        }
        const std::string op = GetStringArg( map, "op", "union" );
        int mode = RGN_OR;
        if ( op == "intersect" ) {
            mode = RGN_AND;
        } else if ( op == "diff" ) {
            mode = RGN_DIFF;
        } else if ( op == "xor" ) {
            mode = RGN_XOR;
        }

        HRGN result = nullptr;
        for ( const auto &sub_value : *regions ) {
            HRGN sub = BuildRegion( sub_value );
            if ( !sub ) {
                continue;
            }
            if ( !result ) {
                result = sub;
                continue;
            }
            CombineRgn( result, result, sub, mode );
            DeleteObject( sub );
        }
        return result;
    }
    return nullptr;
}

HRGN BuildRegion( const flutter::EncodableValue &value ) {
    if ( const auto *map = std::get_if<flutter::EncodableMap>( &value ) ) {
        return BuildRegionFromMap( *map );
    }
    if ( const auto *list = std::get_if<flutter::EncodableList>( &value ) ) {
        // 多个顶层区域取并集
        HRGN result = nullptr;
        for ( const auto &item : *list ) {
            HRGN sub = BuildRegion( item );
            if ( !sub ) {
                continue;
            }
            if ( !result ) {
                result = sub;
                continue;
            }
            CombineRgn( result, result, sub, RGN_OR );
            DeleteObject( sub );
        }
        return result;
    }
    return nullptr;
}

// ── 子窗口 Z 序调整回调 ──────────────────────────────────────

BOOL CALLBACK RaiseChildProc( HWND child, LPARAM ) {
    SetWindowPos( child, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE );
    return TRUE;
}

BOOL CALLBACK LowerChildProc( HWND child, LPARAM ) {
    SetWindowPos( child, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE );
    return TRUE;
}

// AdjustWindowRectExForDpi 在 Win10 1607 以下不可用，动态加载以兼容旧系统。
using AdjustWindowRectExForDpiFn = BOOL( WINAPI * )( LPRECT, DWORD, BOOL, DWORD,
                                                     UINT );

AdjustWindowRectExForDpiFn LoadAdjustWindowRectExForDpi() {
    static AdjustWindowRectExForDpiFn fn = []() -> AdjustWindowRectExForDpiFn {
        HMODULE user32 = GetModuleHandleW( L"user32.dll" );
        if ( !user32 ) {
            return nullptr;
        }
        return reinterpret_cast<AdjustWindowRectExForDpiFn>(
            GetProcAddress( user32, "AdjustWindowRectExForDpi" ) );
    }();
    return fn;
}

// 光标名称 → 系统光标句柄，未知名称回退为默认箭头
HCURSOR LoadCursorByName( const std::string &name ) {
    struct Entry {
        const char *name;
        LPCWSTR id;
    };
    static const Entry kEntries[] = {
        { "arrow", (LPCWSTR)IDC_ARROW },
        { "hand", (LPCWSTR)IDC_HAND },
        { "ibeam", (LPCWSTR)IDC_IBEAM },
        { "wait", (LPCWSTR)IDC_WAIT },
        { "cross", (LPCWSTR)IDC_CROSS },
        { "help", (LPCWSTR)IDC_HELP },
        { "sizeNS", (LPCWSTR)IDC_SIZENS },
        { "sizeWE", (LPCWSTR)IDC_SIZEWE },
        { "sizeNWSE", (LPCWSTR)IDC_SIZENWSE },
        { "sizeNESW", (LPCWSTR)IDC_SIZENESW },
        { "sizeAll", (LPCWSTR)IDC_SIZEALL },
        { "appStarting", (LPCWSTR)IDC_APPSTARTING },
        { "no", (LPCWSTR)IDC_NO },
    };
    for ( const auto &entry : kEntries ) {
        if ( name == entry.name ) {
            return LoadCursorW( nullptr, entry.id );
        }
    }
    return LoadCursorW( nullptr, (LPCWSTR)IDC_ARROW );
}

} // namespace

// ══════════════════════════════════════════════════════════════
//  生命周期
// ══════════════════════════════════════════════════════════════

// static
void WindowController::RegisterWithRegistrar(
    flutter::PluginRegistrarWindows *registrar ) {
    auto plugin = std::make_unique<WindowController>( registrar );
    registrar->AddPlugin( std::move( plugin ) );
}

WindowController::WindowController( flutter::PluginRegistrarWindows *registrar )
    : registrar_( registrar ), messenger_( registrar->messenger() ) {
    // 插件注册时 Flutter 视图可能尚未挂到顶层窗口，先记录视图句柄，
    // 后续调用时再向上解析（见 ResolveHwnd）。
    if ( registrar->GetView() ) {
        hwnd_ = registrar->GetView()->GetNativeWindow();
    }

    ResolveHwnd();

    channel_ = std::make_unique<flutter::MethodChannel<flutter::EncodableValue>>(
        messenger_, kMethodChannelName,
        &flutter::StandardMethodCodec::GetInstance() );
    channel_->SetMethodCallHandler(
        [this]( const flutter::MethodCall<flutter::EncodableValue> &call,
                std::unique_ptr<flutter::MethodResult<flutter::EncodableValue>>
                    result ) { HandleMethodCall( call, std::move( result ) ); } );

    window_proc_delegate_id_ = registrar->RegisterTopLevelWindowProcDelegate(
        [this]( HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam )
            -> std::optional<LRESULT> {
            return HandleWindowMessage( hwnd, message, wparam, lparam );
        } );
}

WindowController::~WindowController() {
    // 先解除回调注册，避免引擎销毁后回调访问已析构的对象。
    if ( registrar_ && window_proc_delegate_id_ != 0 ) {
        registrar_->UnregisterTopLevelWindowProcDelegate( window_proc_delegate_id_ );
        window_proc_delegate_id_ = 0;
    }
    if ( channel_ ) {
        channel_->SetMethodCallHandler( nullptr );
    }
    // 释放通过 WM_SETICON 设置的图标（系统不接管其所有权）
    if ( big_icon_ ) {
        DestroyIcon( big_icon_ );
        big_icon_ = nullptr;
    }
    if ( small_icon_ ) {
        DestroyIcon( small_icon_ );
        small_icon_ = nullptr;
    }
}

// ══════════════════════════════════════════════════════════════
//  DPI 与坐标换算
// ══════════════════════════════════════════════════════════════

UINT WindowController::Dpi() const {
    if ( !hwnd_ ) {
        return 96;
    }
    HMONITOR monitor = MonitorFromWindow( hwnd_, MONITOR_DEFAULTTONEAREST );
    UINT dpi = FlutterDesktopGetDpiForMonitor( monitor );
    return dpi == 0 ? 96 : dpi;
}

double WindowController::DpiScale() const {
    return static_cast<double>( Dpi() ) / 96.0;
}

int WindowController::Scale( int logical ) const {
    return static_cast<int>( std::lround( logical * DpiScale() ) );
}

int WindowController::ScaleBack( int physical ) const {
    return static_cast<int>( std::lround( physical / DpiScale() ) );
}

void WindowController::ResolveHwnd() {
    if ( !registrar_ ) {
        return;
    }
    flutter::FlutterView *view = registrar_->GetView();
    if ( !view ) {
        return;
    }
    HWND view_hwnd = view->GetNativeWindow();
    if ( !view_hwnd ) {
        return;
    }
    // Flutter 视图在插件注册时可能还未挂到顶层窗口，此时 GetAncestor 返回自身；
    // 方法调用发生在消息循环中，届时已完成挂载，可取到真正的顶层窗口。
    HWND root = GetAncestor( view_hwnd, GA_ROOT );
    if ( root ) {
        hwnd_ = root;
    }
}

// ══════════════════════════════════════════════════════════════
//  窗口消息
// ══════════════════════════════════════════════════════════════

std::optional<LRESULT> WindowController::HandleWindowMessage( HWND hwnd,
                                                              UINT message,
                                                              WPARAM wparam,
                                                              LPARAM lparam ) {
    // 该代理只会在顶层窗口上被调用，直接采用传入的句柄。
    if ( hwnd ) {
        hwnd_ = hwnd;
    }
    if ( !hwnd_ ) {
        return std::nullopt;
    }

    switch ( message ) {
    case WM_GETMINMAXINFO: {
        bool constrained = false;
        auto *mmi = reinterpret_cast<MINMAXINFO *>( lparam );
        // 无边框后窗口是 WS_POPUP，系统会把最大化尺寸取成整个显示器尺寸，
        // 从而盖住任务栏。这里改为限制在显示器工作区内，与带边框窗口一致。
        if ( no_border_ && !fullscreen_ && !GetParent( hwnd_ ) ) {
            HMONITOR monitor = MonitorFromWindow( hwnd_, MONITOR_DEFAULTTONEAREST );
            MONITORINFO mi = {};
            mi.cbSize = sizeof( mi );
            if ( monitor && GetMonitorInfoW( monitor, &mi ) ) {
                mmi->ptMaxPosition.x = mi.rcWork.left;
                mmi->ptMaxPosition.y = mi.rcWork.top;
                mmi->ptMaxSize.x = mi.rcWork.right - mi.rcWork.left;
                mmi->ptMaxSize.y = mi.rcWork.bottom - mi.rcWork.top;
                constrained = true;
            }
        }
        if ( min_width_ > 0 ) {
            mmi->ptMinTrackSize.x = Scale( min_width_ );
            constrained = true;
        }
        if ( min_height_ > 0 ) {
            mmi->ptMinTrackSize.y = Scale( min_height_ );
            constrained = true;
        }
        if ( max_width_ > 0 ) {
            mmi->ptMaxTrackSize.x = Scale( max_width_ );
            constrained = true;
        }
        if ( max_height_ > 0 ) {
            mmi->ptMaxTrackSize.y = Scale( max_height_ );
            constrained = true;
        }
        if ( constrained ) {
            return 0;
        }
        break;
    }
    case WM_SIZE:
    case WM_DPICHANGED:
        if ( border_radius_ > 0 && !explicit_region_ ) {
            UpdateRoundedRegion();
        }
        break;
    case WM_SYSCOMMAND:
        // 关闭按钮被禁用时拦截 SC_CLOSE（含 Alt+F4 与点击关闭按钮）
        if ( !close_button_enabled_ && ( wparam & 0xFFF0 ) == SC_CLOSE ) {
            return 0;
        }
        break;
    case WM_SETCURSOR:
        // 鼠标进入客户区时套用设置的光标
        if ( cursor_ && LOWORD( lparam ) == HTCLIENT ) {
            ::SetCursor( cursor_ );
            return TRUE;
        }
        break;
    default:
        break;
    }

    return std::nullopt;
}

// ══════════════════════════════════════════════════════════════
//  方法调用分发
// ══════════════════════════════════════════════════════════════

void WindowController::HandleMethodCall(
    const flutter::MethodCall<flutter::EncodableValue> &call,
    std::unique_ptr<flutter::MethodResult<flutter::EncodableValue>> result ) {
    const std::string &method = call.method_name();

    ResolveHwnd();

    if ( method == "getHwnd" ) {
        result->Success( flutter::EncodableValue(
            static_cast<int64_t>( reinterpret_cast<uintptr_t>( hwnd_ ) ) ) );
        return;
    }

    if ( !hwnd_ || !IsWindow( hwnd_ ) ) {
        result->Error( "no_window", "窗口尚未创建或已销毁" );
        return;
    }

    const flutter::EncodableMap empty_args;
    const flutter::EncodableMap *args =
        std::get_if<flutter::EncodableMap>( call.arguments() );
    if ( !args ) {
        args = &empty_args;
    }

    // ── 查询类 ──
    if ( method == "isChild" ) {
        result->Success( flutter::EncodableValue( GetParent( hwnd_ ) != nullptr ) );
        return;
    }
    if ( method == "getTitle" ) {
        int len = GetWindowTextLengthW( hwnd_ );
        std::wstring title( static_cast<size_t>( len ) + 1, L'\0' );
        if ( len > 0 ) {
            GetWindowTextW( hwnd_, title.data(), len + 1 );
            title.resize( static_cast<size_t>( len ) );
        } else {
            title.clear();
        }
        result->Success( flutter::EncodableValue( Utf8FromWideString( title ) ) );
        return;
    }
    if ( method == "getSize" ) {
        RECT rc = {};
        GetWindowRect( hwnd_, &rc );
        flutter::EncodableMap value;
        value[flutter::EncodableValue( "width" )] = flutter::EncodableValue(
            ScaleBack( static_cast<int>( rc.right - rc.left ) ) );
        value[flutter::EncodableValue( "height" )] = flutter::EncodableValue(
            ScaleBack( static_cast<int>( rc.bottom - rc.top ) ) );
        result->Success( flutter::EncodableValue( value ) );
        return;
    }
    if ( method == "getClientSize" ) {
        RECT rc = {};
        GetClientRect( hwnd_, &rc );
        flutter::EncodableMap value;
        value[flutter::EncodableValue( "width" )] = flutter::EncodableValue(
            ScaleBack( static_cast<int>( rc.right - rc.left ) ) );
        value[flutter::EncodableValue( "height" )] = flutter::EncodableValue(
            ScaleBack( static_cast<int>( rc.bottom - rc.top ) ) );
        result->Success( flutter::EncodableValue( value ) );
        return;
    }
    if ( method == "getPosition" ) {
        RECT rc = {};
        GetWindowRect( hwnd_, &rc );
        flutter::EncodableMap value;
        value[flutter::EncodableValue( "x" )] =
            flutter::EncodableValue( ScaleBack( static_cast<int>( rc.left ) ) );
        value[flutter::EncodableValue( "y" )] =
            flutter::EncodableValue( ScaleBack( static_cast<int>( rc.top ) ) );
        result->Success( flutter::EncodableValue( value ) );
        return;
    }
    if ( method == "getCursorPosition" ) {
        POINT point = {};
        if ( !GetCursorPos( &point ) ) {
            result->Error( "no_cursor", "无法获取光标位置" );
            return;
        }
        flutter::EncodableMap value;
        value[flutter::EncodableValue( "x" )] = flutter::EncodableValue(
            ScaleBack( static_cast<int>( point.x ) ) );
        value[flutter::EncodableValue( "y" )] = flutter::EncodableValue(
            ScaleBack( static_cast<int>( point.y ) ) );
        result->Success( flutter::EncodableValue( value ) );
        return;
    }
    if ( method == "isVisible" ) {
        result->Success( flutter::EncodableValue( IsWindowVisible( hwnd_ ) != 0 ) );
        return;
    }
    if ( method == "isMaximized" ) {
        result->Success( flutter::EncodableValue( IsZoomed( hwnd_ ) != 0 ) );
        return;
    }
    if ( method == "isMinimized" ) {
        result->Success( flutter::EncodableValue( IsIconic( hwnd_ ) != 0 ) );
        return;
    }
    if ( method == "isFullscreen" ) {
        result->Success( flutter::EncodableValue( fullscreen_ ) );
        return;
    }
    if ( method == "isClickThrough" ) {
        result->Success( flutter::EncodableValue( click_through_ ) );
        return;
    }
    if ( method == "getOpacity" ) {
        result->Success( flutter::EncodableValue( static_cast<int32_t>( opacity_ ) ) );
        return;
    }
    if ( method == "getDpiScale" ) {
        result->Success( flutter::EncodableValue( DpiScale() ) );
        return;
    }
    if ( method == "getDesktopSize" || method == "getWorkAreaSize" ) {
        // 多显示器下取窗口所在显示器的范围
        HMONITOR monitor = MonitorFromWindow( hwnd_, MONITOR_DEFAULTTOPRIMARY );
        MONITORINFO mi = {};
        mi.cbSize = sizeof( mi );
        if ( !monitor || !GetMonitorInfoW( monitor, &mi ) ) {
            result->Error( "no_monitor", "无法获取显示器信息" );
            return;
        }
        const RECT &rc = method == "getWorkAreaSize" ? mi.rcWork : mi.rcMonitor;
        flutter::EncodableMap value;
        value[flutter::EncodableValue( "x" )] =
            flutter::EncodableValue( ScaleBack( static_cast<int>( rc.left ) ) );
        value[flutter::EncodableValue( "y" )] =
            flutter::EncodableValue( ScaleBack( static_cast<int>( rc.top ) ) );
        value[flutter::EncodableValue( "width" )] = flutter::EncodableValue(
            ScaleBack( static_cast<int>( rc.right - rc.left ) ) );
        value[flutter::EncodableValue( "height" )] = flutter::EncodableValue(
            ScaleBack( static_cast<int>( rc.bottom - rc.top ) ) );
        result->Success( flutter::EncodableValue( value ) );
        return;
    }

    // ── 操作类 ──
    if ( method == "close" ) {
        ShowWindow( hwnd_, SW_HIDE );
        result->Success();
        return;
    }
    if ( method == "bringToTop" ) {
        BringToTop();
        result->Success();
        return;
    }
    if ( method == "bringToBottom" ) {
        BringToBottom();
        result->Success();
        return;
    }
    if ( method == "changeZOrder" ) {
        int64_t bottom = GetInt64Arg( *args, "bottom", 0 );
        int64_t top = GetInt64Arg( *args, "top", 0 );
        HWND bottom_hwnd = reinterpret_cast<HWND>( static_cast<uintptr_t>( bottom ) );
        HWND top_hwnd = reinterpret_cast<HWND>( static_cast<uintptr_t>( top ) );
        if ( !bottom_hwnd || !top_hwnd || !IsWindow( bottom_hwnd ) ||
             !IsWindow( top_hwnd ) ) {
            result->Error( "invalid_hwnd", "传入的窗口句柄无效" );
            return;
        }
        SetWindowPos( bottom_hwnd, top_hwnd, 0, 0, 0, 0,
                      SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE );
        result->Success();
        return;
    }
    if ( method == "toForeground" ) {
        ToForeground();
        result->Success();
        return;
    }
    if ( method == "setClickThrough" ) {
        SetClickThrough( GetBoolArg( *args, "enable", false ) );
        result->Success();
        return;
    }
    if ( method == "setWindowRgn" ) {
        bool repaint = GetBoolArg( *args, "repaint", true );
        const auto *region_value = FindArg( *args, "region" );
        if ( !region_value || region_value->IsNull() ) {
            explicit_region_ = false;
            ApplyRegion( nullptr, repaint );
            if ( border_radius_ > 0 ) {
                UpdateRoundedRegion();
            }
        } else {
            HRGN region = BuildRegion( *region_value );
            if ( !region ) {
                result->Error( "invalid_region", "裁剪区域配置无效" );
                return;
            }
            explicit_region_ = true;
            ApplyRegion( region, repaint );
        }
        result->Success();
        return;
    }
    if ( method == "setBorderRadius" ) {
        border_radius_ = GetIntArg( *args, "radius", 0 );
        explicit_region_ = false;
        UpdateRoundedRegion();
        result->Success();
        return;
    }
    if ( method == "setTitle" ) {
        SetWindowTextW( hwnd_,
                        WideFromUtf8String( GetStringArg( *args, "title" ) ).c_str() );
        result->Success();
        return;
    }
    if ( method == "setSize" ) {
        SetSize( GetIntArg( *args, "width", 0 ), GetIntArg( *args, "height", 0 ),
                 GetBoolArg( *args, "repaint", true ) );
        result->Success();
        return;
    }
    if ( method == "setClientSize" ) {
        SetClientSize( GetIntArg( *args, "width", 0 ), GetIntArg( *args, "height", 0 ) );
        result->Success();
        return;
    }
    if ( method == "setPosition" ) {
        SetPosition( GetIntArg( *args, "x", 0 ), GetIntArg( *args, "y", 0 ) );
        result->Success();
        return;
    }
    if ( method == "setBounds" ) {
        SetBounds( GetIntArg( *args, "x", 0 ), GetIntArg( *args, "y", 0 ),
                   GetIntArg( *args, "width", 0 ), GetIntArg( *args, "height", 0 ),
                   GetBoolArg( *args, "repaint", true ) );
        result->Success();
        return;
    }
    if ( method == "setRect" ) {
        SetBounds( GetIntArg( *args, "x", 0 ), GetIntArg( *args, "y", 0 ),
                   GetIntArg( *args, "width", 0 ), GetIntArg( *args, "height", 0 ),
                   true );
        result->Success();
        return;
    }
    if ( method == "center" ) {
        Center();
        result->Success();
        return;
    }
    if ( method == "setTopMost" ) {
        SetTopMost( GetBoolArg( *args, "topMost", false ) );
        result->Success();
        return;
    }
    if ( method == "setFullscreen" ) {
        SetFullscreen( GetBoolArg( *args, "fullscreen", false ) );
        result->Success();
        return;
    }
    if ( method == "maximize" ) {
        ShowWindow( hwnd_, SW_MAXIMIZE );
        result->Success();
        return;
    }
    if ( method == "minimize" ) {
        ShowWindow( hwnd_, SW_MINIMIZE );
        result->Success();
        return;
    }
    if ( method == "restore" ) {
        ShowWindow( hwnd_, SW_RESTORE );
        result->Success();
        return;
    }
    if ( method == "setVisible" ) {
        SetVisible( GetBoolArg( *args, "visible", true ) );
        result->Success();
        return;
    }
    if ( method == "setMinSize" ) {
        min_width_ = GetIntArg( *args, "width", 0 );
        min_height_ = GetIntArg( *args, "height", 0 );
        result->Success();
        return;
    }
    if ( method == "setMaxSize" ) {
        max_width_ = GetIntArg( *args, "width", 0 );
        max_height_ = GetIntArg( *args, "height", 0 );
        result->Success();
        return;
    }
    if ( method == "setOpacity" ) {
        SetOpacity( GetIntArg( *args, "opacity", 255 ) );
        result->Success();
        return;
    }

    // ── 窗口样式 / 外观 ──
    if ( method == "getStyleFlags" ) {
        result->Success( flutter::EncodableValue( GetStyleFlags() ) );
        return;
    }
    if ( method == "setNoBorder" ) {
        SetNoBorder( GetBoolArg( *args, "enable", false ) );
        result->Success();
        return;
    }
    if ( method == "setResizable" ) {
        SetResizable( GetBoolArg( *args, "enable", true ) );
        result->Success();
        return;
    }
    if ( method == "setTitleBar" ) {
        SetTitleBar( GetBoolArg( *args, "enable", true ) );
        result->Success();
        return;
    }
    if ( method == "setSystemMenu" ) {
        SetSystemMenu( GetBoolArg( *args, "enable", true ) );
        result->Success();
        return;
    }
    if ( method == "setMinButton" ) {
        SetMinButton( GetBoolArg( *args, "enable", true ) );
        result->Success();
        return;
    }
    if ( method == "setMaxButton" ) {
        SetMaxButton( GetBoolArg( *args, "enable", true ) );
        result->Success();
        return;
    }
    if ( method == "setCloseButton" ) {
        SetCloseButton( GetBoolArg( *args, "enable", true ) );
        result->Success();
        return;
    }
    if ( method == "setClipChildren" ) {
        SetClipChildren( GetBoolArg( *args, "enable", true ) );
        result->Success();
        return;
    }
    if ( method == "setClipSiblings" ) {
        SetClipSiblings( GetBoolArg( *args, "enable", true ) );
        result->Success();
        return;
    }
    if ( method == "setTransparentBackground" ) {
        SetTransparentBackground( GetBoolArg( *args, "enable", false ) );
        result->Success();
        return;
    }
    if ( method == "setShowInTaskbar" ) {
        SetShowInTaskbar( GetBoolArg( *args, "show", true ) );
        result->Success();
        return;
    }
    if ( method == "setCursor" ) {
        SetWindowCursor( GetStringArg( *args, "cursor", "arrow" ) );
        result->Success();
        return;
    }
    if ( method == "setIcon" ) {
        // 图标来源二选一：文件路径或内存中的 .ico 数据
        const std::string path = GetStringArg( *args, "path" );
        const auto *bytes_value = FindArg( *args, "bytes" );
        const auto *bytes =
            bytes_value ? std::get_if<std::vector<uint8_t>>( bytes_value )
                        : nullptr;
        // 注意：Windows SDK 中 small 是 char 的宏别名，不能用作变量名
        const bool use_small_icon = GetBoolArg( *args, "small", false );
        const int width = GetIntArg( *args, "width", 0 );
        const int height = GetIntArg( *args, "height", 0 );

        bool applied = false;
        if ( bytes && !bytes->empty() ) {
            applied = SetIconFromMemory( *bytes, use_small_icon, width, height );
        } else if ( !path.empty() ) {
            applied = SetIcon( path, use_small_icon, width, height );
        } else {
            result->Error( "invalid_argument", "图标路径与图标数据不能同时为空" );
            return;
        }
        if ( !applied ) {
            result->Error( "invalid_icon", "图标加载失败" );
            return;
        }
        result->Success();
        return;
    }

    result->NotImplemented();
}

// ══════════════════════════════════════════════════════════════
//  具体操作实现
// ══════════════════════════════════════════════════════════════

void WindowController::ApplyRegion( HRGN region, bool repaint ) {
    if ( !hwnd_ ) {
        if ( region ) {
            DeleteObject( region );
        }
        return;
    }
    // 成功后区域所有权归系统，失败则需自行释放
    if ( ::SetWindowRgn( hwnd_, region, repaint ? TRUE : FALSE ) == 0 && region ) {
        DeleteObject( region );
    }
}

void WindowController::UpdateRoundedRegion() {
    if ( !hwnd_ || fullscreen_ ) {
        return;
    }
    if ( explicit_region_ ) {
        return;
    }
    // 最大化时客户区铺满整个工作区，圆角会裁掉屏幕四角露出桌面，直接取消裁剪
    if ( IsZoomed( hwnd_ ) ) {
        ApplyRegion( nullptr, true );
        return;
    }
    if ( border_radius_ <= 0 ) {
        ApplyRegion( nullptr, true );
        return;
    }
    RECT rc = {};
    GetClientRect( hwnd_, &rc );
    int radius = Scale( border_radius_ );
    HRGN region = CreateRoundRectRgn(
        0, 0, static_cast<int>( rc.right - rc.left ) + 1,
        static_cast<int>( rc.bottom - rc.top ) + 1, radius * 2, radius * 2 );
    ApplyRegion( region, true );
}

void WindowController::BringToTop() {
    SetWindowPos( hwnd_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE );
    EnumChildWindows( hwnd_, RaiseChildProc, 0 );
}

void WindowController::BringToBottom() {
    if ( GetParent( hwnd_ ) ) {
        SetWindowPos( hwnd_, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE );
    } else {
        SetWindowPos( hwnd_, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE );
        SetWindowPos( hwnd_, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE );
    }
    EnumChildWindows( hwnd_, LowerChildProc, 0 );
}

void WindowController::SetClickThrough( bool enable ) {
    if ( click_through_ == enable ) {
        return;
    }
    click_through_ = enable;
    LONG ex_style = GetWindowLongW( hwnd_, GWL_EXSTYLE );
    if ( enable ) {
        ex_style |= WS_EX_LAYERED | WS_EX_TRANSPARENT;
        SetWindowLongW( hwnd_, GWL_EXSTYLE, ex_style );
        SetLayeredWindowAttributes( hwnd_, 0, opacity_, LWA_ALPHA );
    } else {
        ex_style &= ~( WS_EX_LAYERED | WS_EX_TRANSPARENT );
        SetWindowLongW( hwnd_, GWL_EXSTYLE, ex_style );
    }
    SetWindowPos( hwnd_, nullptr, 0, 0, 0, 0,
                  SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED );
}

void WindowController::SetSize( int width, int height, bool repaint ) {
    if ( width <= 0 || height <= 0 ) {
        return;
    }
    RECT rc = {};
    GetWindowRect( hwnd_, &rc );
    POINT origin = { rc.left, rc.top };
    if ( HWND parent = GetParent( hwnd_ ) ) {
        ScreenToClient( parent, &origin );
    }
    SetWindowPos( hwnd_, nullptr, origin.x, origin.y, Scale( width ), Scale( height ),
                  SWP_NOZORDER | ( repaint ? 0 : SWP_NOREDRAW ) );
}

void WindowController::SetClientSize( int width, int height ) {
    if ( width <= 0 || height <= 0 ) {
        return;
    }
    RECT rc = {};
    GetWindowRect( hwnd_, &rc );
    POINT origin = { rc.left, rc.top };
    if ( HWND parent = GetParent( hwnd_ ) ) {
        ScreenToClient( parent, &origin );
    }
    RECT client = { 0, 0, Scale( width ), Scale( height ) };
    DWORD style = GetWindowLongW( hwnd_, GWL_STYLE );
    DWORD ex_style = GetWindowLongW( hwnd_, GWL_EXSTYLE );
    BOOL has_menu = GetMenu( hwnd_ ) != nullptr ? TRUE : FALSE;

    auto adjust = LoadAdjustWindowRectExForDpi();
    if ( !adjust || !adjust( &client, style, has_menu, ex_style, Dpi() ) ) {
        AdjustWindowRectEx( &client, style, has_menu, ex_style );
    }

    SetWindowPos( hwnd_, nullptr, origin.x, origin.y,
                  client.right - client.left, client.bottom - client.top,
                  SWP_NOZORDER );
}

void WindowController::SetPosition( int x, int y ) {
    SetWindowPos( hwnd_, nullptr, Scale( x ), Scale( y ), 0, 0,
                  SWP_NOSIZE | SWP_NOZORDER );
}

void WindowController::SetBounds( int x, int y, int width, int height, bool repaint ) {
    if ( width <= 0 || height <= 0 ) {
        return;
    }
    // 位置与尺寸在同一次 SetWindowPos 中生效，避免两次调用之间的中间态闪烁
    SetWindowPos( hwnd_, nullptr, Scale( x ), Scale( y ), Scale( width ), Scale( height ),
                  SWP_NOZORDER | ( repaint ? 0 : SWP_NOREDRAW ) );
}

void WindowController::Center() {
    RECT rc = {};
    GetWindowRect( hwnd_, &rc );
    int width = static_cast<int>( rc.right - rc.left );
    int height = static_cast<int>( rc.bottom - rc.top );

    HMONITOR monitor = MonitorFromWindow( hwnd_, MONITOR_DEFAULTTONEAREST );
    MONITORINFO mi = {};
    mi.cbSize = sizeof( mi );
    if ( !GetMonitorInfoW( monitor, &mi ) ) {
        mi.rcWork = { 0, 0, GetSystemMetrics( SM_CXSCREEN ),
                      GetSystemMetrics( SM_CYSCREEN ) };
    }
    int x = mi.rcWork.left +
            ( ( static_cast<int>( mi.rcWork.right - mi.rcWork.left ) - width ) / 2 );
    int y = mi.rcWork.top +
            ( ( static_cast<int>( mi.rcWork.bottom - mi.rcWork.top ) - height ) / 2 );
    SetWindowPos( hwnd_, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER );
}

void WindowController::SetTopMost( bool topMost ) {
    SetWindowPos( hwnd_, topMost ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                  SWP_NOMOVE | SWP_NOSIZE );
}

void WindowController::SetFullscreen( bool fullscreen ) {
    if ( fullscreen_ == fullscreen || GetParent( hwnd_ ) ) {
        return;
    }

    if ( fullscreen ) {
        GetWindowRect( hwnd_, &saved_rect_ );
        saved_style_ = GetWindowLongW( hwnd_, GWL_STYLE );
        saved_ex_style_ = GetWindowLongW( hwnd_, GWL_EXSTYLE );

        ShowWindow( hwnd_, SW_SHOW );
        ::SetWindowRgn( hwnd_, nullptr, FALSE );

        SetWindowLongW( hwnd_, GWL_STYLE,
                        WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | WS_VISIBLE );
        SetWindowLongW( hwnd_, GWL_EXSTYLE, saved_ex_style_ | WS_EX_TOPMOST );

        HMONITOR monitor = MonitorFromWindow( hwnd_, MONITOR_DEFAULTTONEAREST );
        MONITORINFO mi = {};
        mi.cbSize = sizeof( mi );
        if ( !GetMonitorInfoW( monitor, &mi ) ) {
            mi.rcMonitor = { 0, 0, GetSystemMetrics( SM_CXSCREEN ),
                             GetSystemMetrics( SM_CYSCREEN ) };
        }
        SetWindowPos( hwnd_, HWND_TOPMOST, mi.rcMonitor.left, mi.rcMonitor.top,
                      mi.rcMonitor.right - mi.rcMonitor.left,
                      mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED );
    } else {
        fullscreen_ = false;
        SetWindowLongW( hwnd_, GWL_STYLE, saved_style_ );
        SetWindowLongW( hwnd_, GWL_EXSTYLE, saved_ex_style_ );
        SetWindowPos( hwnd_, HWND_NOTOPMOST, saved_rect_.left, saved_rect_.top,
                      saved_rect_.right - saved_rect_.left,
                      saved_rect_.bottom - saved_rect_.top, SWP_FRAMECHANGED );
        UpdateRoundedRegion();
    }

    fullscreen_ = fullscreen;
}

void WindowController::SetVisible( bool visible ) {
    if ( !visible ) {
        ShowWindow( hwnd_, SW_HIDE );
        return;
    }
    // 最小化状态下 SW_SHOW 不会还原窗口，必须显式 SW_RESTORE
    ShowWindow( hwnd_, IsIconic( hwnd_ ) ? SW_RESTORE : SW_SHOW );
}

void WindowController::ToForeground() {
    if ( !hwnd_ ) {
        return;
    }
    // 最小化窗口只设置前台不会展开，需要先还原再置前
    if ( IsIconic( hwnd_ ) ) {
        ShowWindow( hwnd_, SW_RESTORE );
    }
    SetForegroundWindow( hwnd_ );
}

void WindowController::SetOpacity( int opacity ) {
    int clamped = opacity < 0 ? 0 : ( opacity > 255 ? 255 : opacity );
    opacity_ = static_cast<BYTE>( clamped );

    DWORD ex_style = GetWindowLongW( hwnd_, GWL_EXSTYLE );
    if ( opacity_ < 255 || click_through_ ) {
        ex_style |= WS_EX_LAYERED;
        SetWindowLongW( hwnd_, GWL_EXSTYLE, ex_style );
        SetLayeredWindowAttributes( hwnd_, 0, opacity_, LWA_ALPHA );
    } else {
        ex_style &= ~WS_EX_LAYERED;
        SetWindowLongW( hwnd_, GWL_EXSTYLE, ex_style );
    }
}

// ══════════════════════════════════════════════════════════════
//  窗口样式 / 外观
// ══════════════════════════════════════════════════════════════

void WindowController::UpdateStyleBits( DWORD remove_bits, DWORD add_bits ) {
    if ( !hwnd_ ) {
        return;
    }
    DWORD style = GetWindowLongW( hwnd_, GWL_STYLE );
    DWORD updated = ( style & ~remove_bits ) | add_bits;
    if ( updated == style ) {
        return;
    }
    SetWindowLongW( hwnd_, GWL_STYLE, updated );
    // 非客户区发生变化，需要 SWP_FRAMECHANGED 让系统重新计算边框
    SetWindowPos( hwnd_, nullptr, 0, 0, 0, 0,
                  SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                      SWP_FRAMECHANGED );
    // 边框变化会改变客户区尺寸，圆角裁剪区域需要同步刷新
    if ( border_radius_ > 0 && !explicit_region_ ) {
        UpdateRoundedRegion();
    }
}

void WindowController::SetNoBorder( bool enable ) {
    if ( !hwnd_ || no_border_ == enable ) {
        return;
    }

    DWORD style = GetWindowLongW( hwnd_, GWL_STYLE );
    DWORD ex_style = GetWindowLongW( hwnd_, GWL_EXSTYLE );

    if ( enable ) {
        // 保存进入无边框前的样式，便于还原
        borderless_style_ = style;
        borderless_ex_style_ = ex_style;
        style &= ~WS_OVERLAPPEDWINDOW;
        style |= WS_POPUP | WS_MINIMIZEBOX;
        // 无边框窗口默认不进任务栏，这里补上 WS_EX_APPWINDOW 保持任务栏图标
        ex_style |= WS_EX_APPWINDOW;
    } else {
        style = borderless_style_ != 0 ? borderless_style_ : style;
        // 保留其它接口可能已修改的扩展样式位
        ex_style = ( borderless_ex_style_ != 0 ? borderless_ex_style_ : ex_style ) |
                   ( ex_style & ( WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TRANSPARENT ) );
        style &= ~WS_POPUP;
    }

    no_border_ = enable;
    SetWindowLongW( hwnd_, GWL_STYLE, style );
    SetWindowLongW( hwnd_, GWL_EXSTYLE, ex_style );
    SetWindowPos( hwnd_, nullptr, 0, 0, 0, 0,
                  SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                      SWP_FRAMECHANGED );

    if ( border_radius_ > 0 && !explicit_region_ ) {
        UpdateRoundedRegion();
    }
}

void WindowController::SetResizable( bool enable ) {
    UpdateStyleBits( enable ? 0 : WS_THICKFRAME, enable ? WS_THICKFRAME : 0 );
}

void WindowController::SetTitleBar( bool enable ) {
    UpdateStyleBits( enable ? 0 : WS_CAPTION, enable ? WS_CAPTION : 0 );
}

void WindowController::SetSystemMenu( bool enable ) {
    UpdateStyleBits( enable ? 0 : WS_SYSMENU, enable ? WS_SYSMENU : 0 );
}

void WindowController::SetMinButton( bool enable ) {
    UpdateStyleBits( enable ? 0 : WS_MINIMIZEBOX, enable ? WS_MINIMIZEBOX : 0 );
}

void WindowController::SetMaxButton( bool enable ) {
    UpdateStyleBits( enable ? 0 : WS_MAXIMIZEBOX, enable ? WS_MAXIMIZEBOX : 0 );
}

void WindowController::SetCloseButton( bool enable ) {
    if ( !hwnd_ || close_button_enabled_ == enable ) {
        return;
    }
    close_button_enabled_ = enable;
    // Win32 不支持单独移除关闭按钮，改为置灰系统菜单项 + 拦截 SC_CLOSE
    HMENU menu = GetSystemMenu( hwnd_, FALSE );
    if ( menu ) {
        EnableMenuItem( menu, SC_CLOSE,
                        MF_BYCOMMAND | ( enable ? MF_ENABLED : MF_GRAYED ) );
    }
}

void WindowController::SetClipChildren( bool enable ) {
    UpdateStyleBits( enable ? 0 : WS_CLIPCHILDREN,
                     enable ? WS_CLIPCHILDREN : 0 );
}

void WindowController::SetClipSiblings( bool enable ) {
    UpdateStyleBits( enable ? 0 : WS_CLIPSIBLINGS,
                     enable ? WS_CLIPSIBLINGS : 0 );
}

void WindowController::SetTransparentBackground( bool enable ) {
    if ( !hwnd_ || transparent_background_ == enable ) {
        return;
    }
    transparent_background_ = enable;

    // 置空窗口类背景画刷，让系统不再擦除背景（Flutter 视图自身负责绘制）
    HBRUSH brush = enable ? nullptr
                          : reinterpret_cast<HBRUSH>( COLOR_WINDOW + 1 );
    SetClassLongPtrW( hwnd_, GCLP_HBRBACKGROUND, reinterpret_cast<LONG_PTR>( brush ) );

    // 子控件场景下同时加上 WS_EX_TRANSPARENT，与 Widget::Config 语义一致
    DWORD ex_style = GetWindowLongW( hwnd_, GWL_EXSTYLE );
    if ( GetParent( hwnd_ ) ) {
        if ( enable ) {
            ex_style |= WS_EX_TRANSPARENT;
        } else {
            ex_style &= ~WS_EX_TRANSPARENT;
        }
        SetWindowLongW( hwnd_, GWL_EXSTYLE, ex_style );
    }

    InvalidateRect( hwnd_, nullptr, TRUE );
}

void WindowController::SetShowInTaskbar( bool show ) {
    if ( !hwnd_ ) {
        return;
    }
    DWORD ex_style = GetWindowLongW( hwnd_, GWL_EXSTYLE );
    DWORD updated = ex_style;
    if ( show ) {
        updated &= ~WS_EX_TOOLWINDOW;
        updated |= ( no_border_ ? WS_EX_APPWINDOW : 0 );
    } else {
        updated |= WS_EX_TOOLWINDOW;
        updated &= ~WS_EX_APPWINDOW;
    }
    if ( updated == ex_style ) {
        return;
    }

    SetWindowLongW( hwnd_, GWL_EXSTYLE, updated );

    // 任务栏按钮的增删需要隐藏/显示窗口才会生效
    bool visible = IsWindowVisible( hwnd_ ) != 0;
    if ( visible ) {
        ShowWindow( hwnd_, SW_HIDE );
    }
    SetWindowPos( hwnd_, nullptr, 0, 0, 0, 0,
                  SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                      SWP_FRAMECHANGED );
    if ( visible ) {
        ShowWindow( hwnd_, SW_SHOW );
    }
}

void WindowController::SetWindowCursor( const std::string &cursor_name ) {
    if ( !hwnd_ ) {
        return;
    }
    HCURSOR cursor = LoadCursorByName( cursor_name );
    if ( !cursor ) {
        return;
    }
    cursor_ = cursor;

    // 顶层窗口与 Flutter 视图的窗口类都更新，覆盖非客户区与客户区
    SetClassLongPtrW( hwnd_, GCLP_HCURSOR, reinterpret_cast<LONG_PTR>( cursor ) );
    if ( registrar_ ) {
        if ( flutter::FlutterView *view = registrar_->GetView() ) {
            if ( HWND view_hwnd = view->GetNativeWindow() ) {
                SetClassLongPtrW( view_hwnd, GCLP_HCURSOR,
                                  reinterpret_cast<LONG_PTR>( cursor ) );
            }
        }
    }

    // 光标在窗口内时立即刷新
    POINT point = {};
    if ( GetCursorPos( &point ) ) {
        RECT rc = {};
        GetWindowRect( hwnd_, &rc );
        if ( PtInRect( &rc, point ) ) {
            ::SetCursor( cursor );
        }
    }
}

bool WindowController::SetIcon( const std::string &path, bool use_small_icon,
                                int width, int height ) {
    if ( !hwnd_ ) {
        return false;
    }
    return ApplyIcon( IconFromFile( path, width, height ), use_small_icon );
}

bool WindowController::SetIconFromMemory( const std::vector<uint8_t> &data,
                                          bool use_small_icon, int width,
                                          int height ) {
    if ( !hwnd_ ) {
        return false;
    }
    return ApplyIcon( IconFromMemory( data, width, height ), use_small_icon );
}

bool WindowController::ApplyIcon( HICON icon, bool use_small_icon ) {
    if ( !hwnd_ || !icon ) {
        return false;
    }

    HICON &slot = use_small_icon ? small_icon_ : big_icon_;
    HICON previous = slot;
    slot = icon;

    SendMessageW( hwnd_, WM_SETICON, use_small_icon ? ICON_SMALL : ICON_BIG,
                  reinterpret_cast<LPARAM>( icon ) );
    if ( use_small_icon ) {
        // ICON_SMALL2 是任务栏/Alt+Tab 使用的小图标
        SendMessageW( hwnd_, WM_SETICON, ICON_SMALL2,
                      reinterpret_cast<LPARAM>( icon ) );
    }
    if ( previous ) {
        DestroyIcon( previous );
    }
    return true;
}

flutter::EncodableMap WindowController::GetStyleFlags() const {
    flutter::EncodableMap flags;
    DWORD style = hwnd_ ? GetWindowLongW( hwnd_, GWL_STYLE ) : 0;
    DWORD ex_style = hwnd_ ? GetWindowLongW( hwnd_, GWL_EXSTYLE ) : 0;

    auto set = [&flags]( const char *key, bool value ) {
        flags[flutter::EncodableValue( key )] = flutter::EncodableValue( value );
    };

    set( "noBorder", no_border_ );
    set( "resizable", ( style & WS_THICKFRAME ) != 0 );
    set( "titleBar", ( style & WS_CAPTION ) != 0 );
    set( "systemMenu", ( style & WS_SYSMENU ) != 0 );
    set( "minButton", ( style & WS_MINIMIZEBOX ) != 0 );
    set( "maxButton", ( style & WS_MAXIMIZEBOX ) != 0 );
    set( "closeButton", close_button_enabled_ );
    set( "clipChildren", ( style & WS_CLIPCHILDREN ) != 0 );
    set( "clipSiblings", ( style & WS_CLIPSIBLINGS ) != 0 );
    set( "transparentBackground", transparent_background_ );
    set( "showInTaskbar", ( ex_style & WS_EX_TOOLWINDOW ) == 0 );
    set( "cursor", cursor_ != nullptr );
    return flags;
}

} // namespace windows_plus