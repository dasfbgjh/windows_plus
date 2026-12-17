#include "tray_controller.h"
#include "utils.h"

#include <utility>

namespace windows_plus {

namespace {

constexpr char kMethodChannelName[] = "widget_tray";
constexpr char kEventChannelName[] = "widget_tray/events";

} // namespace

// static
void TrayController::RegisterWithRegistrar(
    flutter::PluginRegistrarWindows *registrar ) {
    auto plugin = std::make_unique<TrayController>( registrar );
    registrar->AddPlugin( std::move( plugin ) );
}

TrayController::TrayController( flutter::PluginRegistrarWindows *registrar )
    : registrar_( registrar ) {
    auto *messenger = registrar->messenger();

    channel_ = std::make_unique<flutter::MethodChannel<flutter::EncodableValue>>(
        messenger, kMethodChannelName,
        &flutter::StandardMethodCodec::GetInstance() );
    channel_->SetMethodCallHandler(
        [this]( const flutter::MethodCall<flutter::EncodableValue> &call,
                std::unique_ptr<flutter::MethodResult<flutter::EncodableValue>>
                    result ) { HandleMethodCall( call, std::move( result ) ); } );

    event_channel_ =
        std::make_unique<flutter::EventChannel<flutter::EncodableValue>>(
            messenger, kEventChannelName,
            &flutter::StandardMethodCodec::GetInstance() );
    event_channel_->SetStreamHandler(
        std::make_unique<
            flutter::StreamHandlerFunctions<flutter::EncodableValue>>(
            [this]( const flutter::EncodableValue *,
                    std::unique_ptr<flutter::EventSink<flutter::EncodableValue>> &&
                        events )
                -> std::unique_ptr<
                    flutter::StreamHandlerError<flutter::EncodableValue>> {
                sink_ = std::move( events );
                return nullptr;
            },
            [this]( const flutter::EncodableValue * )
                -> std::unique_ptr<
                    flutter::StreamHandlerError<flutter::EncodableValue>> {
                sink_.reset();
                return nullptr;
            } ) );
}

TrayController::~TrayController() {
    if ( channel_ ) {
        channel_->SetMethodCallHandler( nullptr );
    }
    if ( event_channel_ ) {
        event_channel_->SetStreamHandler( nullptr );
    }
    tray_.reset();
    ReleaseIcon();
}

void TrayController::EmitEvent( const char *type,
                                const std::string &item_id ) {
    if ( !sink_ ) {
        return;
    }
    flutter::EncodableMap event;
    event[flutter::EncodableValue( "type" )] = flutter::EncodableValue( type );
    if ( !item_id.empty() ) {
        event[flutter::EncodableValue( "itemId" )] =
            flutter::EncodableValue( item_id );
    }
    sink_->Success( flutter::EncodableValue( event ) );
}

HICON TrayController::LoadIconFromArgs( const flutter::EncodableMap &args,
                                        bool *owned ) const {
    *owned = false;

    const auto *bytes_value = FindArg( args, "bytes" );
    const auto *bytes = bytes_value
                            ? std::get_if<std::vector<uint8_t>>( bytes_value )
                            : nullptr;
    const std::string path = GetStringArg( args, "path" );
    const int width = GetIntArg( args, "width", 0 );
    const int height = GetIntArg( args, "height", 0 );

    HICON icon = nullptr;
    if ( bytes && !bytes->empty() ) {
        icon = IconFromMemory( *bytes, width, height );
        if ( !icon ) {
            return nullptr;
        }
        *owned = true;
        return icon;
    }

    if ( !path.empty() ) {
        icon = IconFromFile( path, width, height );
        if ( !icon ) {
            return nullptr;
        }
        *owned = true;
        return icon;
    }

    // 未提供图标源时退回系统默认图标（共享资源，不可销毁）
    return ::LoadIconW( nullptr,
                        reinterpret_cast<LPCWSTR>( IDI_APPLICATION ) );
}

void TrayController::ReleaseIcon() {
    // 系统默认图标是共享资源，不能 DestroyIcon
    if ( icon_ && icon_owned_ ) {
        DestroyIcon( icon_ );
    }
    icon_ = nullptr;
    icon_owned_ = false;
}

std::vector<TrayIcon::MenuItem> TrayController::ParseMenuItems(
    const flutter::EncodableList &items ) const {
    std::vector<TrayIcon::MenuItem> result;
    result.reserve( items.size() );

    for ( const auto &value : items ) {
        const auto *map = std::get_if<flutter::EncodableMap>( &value );
        if ( !map ) {
            continue;
        }

        TrayIcon::MenuItem item;
        item.id = GetStringArg( *map, "id" );
        item.text = GetStringArg( *map, "text" );
        item.separator = GetBoolArg( *map, "separator", false );
        item.disabled = GetBoolArg( *map, "disabled", false );
        item.checked = GetBoolArg( *map, "checked", false );
        item.bold = GetBoolArg( *map, "bold", false );
        item.radio_check = GetBoolArg( *map, "radioCheck", false );
        item.bar_break = GetBoolArg( *map, "barBreak", false );

        if ( const auto *children = FindArg( *map, "children" ) ) {
            if ( const auto *list =
                     std::get_if<flutter::EncodableList>( children ) ) {
                item.children = ParseMenuItems( *list );
            }
        }

        result.push_back( std::move( item ) );
    }

    return result;
}

void TrayController::HandleMethodCall(
    const flutter::MethodCall<flutter::EncodableValue> &call,
    std::unique_ptr<flutter::MethodResult<flutter::EncodableValue>> result ) {
    const std::string &method = call.method_name();

    static const flutter::EncodableMap kEmptyArgs;
    const flutter::EncodableMap *args = nullptr;
    if ( call.arguments() ) {
        args = std::get_if<flutter::EncodableMap>( call.arguments() );
    }
    const flutter::EncodableMap &map = args ? *args : kEmptyArgs;

    if ( method == "create" ) {
        if ( tray_ ) {
            result->Error( "already_created", "托盘图标已创建" );
            return;
        }

        bool owned = false;
        HICON icon = LoadIconFromArgs( map, &owned );
        if ( !icon ) {
            result->Error( "invalid_icon", "图标加载失败" );
            return;
        }
        icon_ = icon;
        icon_owned_ = owned;

        auto tray = std::make_unique<TrayIcon>();
        TrayIcon::Config config;
        config.icon = icon_;
        config.tip = GetStringArg( map, "tip" );
        config.show_on_create = GetBoolArg( map, "show", true );

        if ( !tray->Create( config ) ) {
            ReleaseIcon();
            result->Error( "create_failed", "托盘图标创建失败" );
            return;
        }

        tray->SetOnClick( [this]() { EmitEvent( "click", {} ); } );
        tray->SetOnDoubleClick( [this]() { EmitEvent( "doubleClick", {} ); } );
        tray->SetOnRightClick( [this]() { EmitEvent( "rightClick", {} ); } );

        tray_ = std::move( tray );
        result->Success();
        return;
    }

    // 除 create 外的方法都要求托盘已创建
    if ( !tray_ ) {
        result->Error( "not_created", "托盘图标尚未创建" );
        return;
    }

    if ( method == "destroy" ) {
        tray_.reset();
        ReleaseIcon();
        result->Success();
        return;
    }
    if ( method == "show" ) {
        tray_->Show();
        result->Success();
        return;
    }
    if ( method == "hide" ) {
        tray_->Hide();
        result->Success();
        return;
    }
    if ( method == "isVisible" ) {
        result->Success( flutter::EncodableValue( tray_->IsVisible() ) );
        return;
    }
    if ( method == "setIcon" ) {
        bool owned = false;
        HICON icon = LoadIconFromArgs( map, &owned );
        if ( !icon ) {
            result->Error( "invalid_icon", "图标加载失败" );
            return;
        }
        ReleaseIcon();
        icon_ = icon;
        icon_owned_ = owned;
        tray_->SetIcon( icon_ );
        result->Success();
        return;
    }
    if ( method == "setTip" ) {
        tray_->SetTip( GetStringArg( map, "tip" ) );
        result->Success();
        return;
    }
    if ( method == "setMenuItems" ) {
        const auto *items = FindArg( map, "items" );
        const auto *list = items
                               ? std::get_if<flutter::EncodableList>( items )
                               : nullptr;
        tray_->SetMenuItems(
            list ? ParseMenuItems( *list )
                 : std::vector<TrayIcon::MenuItem>(),
            [this]( const std::string &item_id ) {
                EmitEvent( "menuItem", item_id );
            } );
        result->Success();
        return;
    }
    if ( method == "showContextMenu" ) {
        tray_->ShowContextMenu();
        result->Success();
        return;
    }

    result->NotImplemented();
}

} // namespace windows_plus