#include "system_controller.h"
#include "utils.h"

#include <knownfolders.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>
#include <utility>

namespace windows_plus {

namespace {

constexpr char kMethodChannelName[] = "widget_system";

// 多选时返回的路径总长度可能较长，缓冲区留足空间
constexpr size_t kDialogPathBufferSize = 32768;

// 在需要 COM 的对话框调用期间确保 COM 已初始化。
class ComScope {
public:
    ComScope() {
        result_ =
            CoInitializeEx( nullptr,
                            COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE );
    }

    ~ComScope() {
        if ( SUCCEEDED( result_ ) ) {
            CoUninitialize();
        }
    }

    // RPC_E_CHANGED_MODE 表示线程已以其他模式初始化，COM 仍可正常使用
    bool Ok() const {
        return SUCCEEDED( result_ ) || result_ == RPC_E_CHANGED_MODE;
    }

private:
    HRESULT result_ = E_FAIL;
};

// 去掉路径末尾的目录分隔符（保留根路径，如 "C:\"）
std::wstring TrimTrailingSeparator( std::wstring path ) {
    while ( path.size() > 3 ) {
        const wchar_t last = path.back();
        if ( last != L'\\' && last != L'/' ) {
            break;
        }
        path.pop_back();
    }
    return path;
}

std::wstring JoinPath( const std::wstring &dir, const std::wstring &name ) {
    if ( dir.empty() ) {
        return name;
    }
    const wchar_t last = dir.back();
    if ( last == L'\\' || last == L'/' ) {
        return dir + name;
    }
    return dir + L"\\" + name;
}

// 构建 OPENFILENAMEW 的过滤器串：每项 "显示名 (规格)\0规格\0"，以空串结尾
std::wstring BuildFilterString( const flutter::EncodableMap &args ) {
    std::wstring filter;
    const auto *filters_value = FindArg( args, "filters" );
    const auto *filters =
        filters_value ? std::get_if<flutter::EncodableList>( filters_value )
                      : nullptr;
    if ( filters ) {
        for ( const auto &item : *filters ) {
            const auto *entry = std::get_if<flutter::EncodableMap>( &item );
            if ( !entry ) {
                continue;
            }
            std::wstring name =
                WideFromUtf8String( GetStringArg( *entry, "name" ) );
            std::wstring spec =
                WideFromUtf8String( GetStringArg( *entry, "spec" ) );
            if ( spec.empty() ) {
                continue;
            }
            if ( name.empty() ) {
                name = spec;
            }
            filter += name + L" (" + spec + L")";
            filter.push_back( L'\0' );
            filter += spec;
            filter.push_back( L'\0' );
        }
    }
    if ( filter.empty() ) {
        filter += L"All Files (*.*)";
        filter.push_back( L'\0' );
        filter += L"*.*";
        filter.push_back( L'\0' );
    }
    filter.push_back( L'\0' );
    return filter;
}

// 解析 OFN_ALLOWMULTISELECT 的返回值：
// 单选时为完整路径；多选时为 "目录\0文件名\0文件名\0..."。
std::vector<std::wstring> ParseMultiSelectResult( const wchar_t *buffer ) {
    std::vector<std::wstring> paths;
    if ( !buffer || !*buffer ) {
        return paths;
    }

    std::vector<std::wstring> tokens;
    const wchar_t *cursor = buffer;
    while ( *cursor ) {
        std::wstring token( cursor );
        cursor += token.size() + 1;
        tokens.push_back( std::move( token ) );
    }

    if ( tokens.size() == 1 ) {
        paths.push_back( std::move( tokens.front() ) );
        return paths;
    }

    const std::wstring &dir = tokens.front();
    for ( size_t i = 1; i < tokens.size(); ++i ) {
        // 个别情况下后续项已是完整路径，直接使用
        if ( tokens[i].find( L'\\' ) != std::wstring::npos ||
             tokens[i].find( L':' ) != std::wstring::npos ) {
            paths.push_back( std::move( tokens[i] ) );
        } else {
            paths.push_back( JoinPath( dir, tokens[i] ) );
        }
    }
    return paths;
}

// 基于 GetOpenFileNameW 的文件选择对话框，支持单选与多选
std::vector<std::string> RunOpenFileDialog( HWND owner,
                                            const flutter::EncodableMap &args ) {
    const std::wstring title =
        WideFromUtf8String( GetStringArg( args, "title" ) );
    const std::wstring default_dir =
        WideFromUtf8String( GetStringArg( args, "defaultDir" ) );
    const std::wstring default_filename =
        WideFromUtf8String( GetStringArg( args, "defaultFilename" ) );
    const bool multi_select = GetBoolArg( args, "multiSelect", false );
    const std::wstring filter = BuildFilterString( args );

    std::vector<wchar_t> buffer( kDialogPathBufferSize, L'\0' );
    const size_t copy_length =
        (std::min)( default_filename.size(), buffer.size() - 1 );
    std::copy( default_filename.begin(),
               default_filename.begin() + copy_length, buffer.begin() );

    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof( ofn );
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter.c_str();
    ofn.lpstrFile = buffer.data();
    ofn.nMaxFile = static_cast<DWORD>( buffer.size() );
    ofn.lpstrTitle = title.empty() ? nullptr : title.c_str();
    ofn.lpstrInitialDir = default_dir.empty() ? nullptr : default_dir.c_str();
    ofn.Flags =
        OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if ( multi_select ) {
        ofn.Flags |= OFN_ALLOWMULTISELECT;
    }

    if ( !GetOpenFileNameW( &ofn ) ) {
        return {};
    }

    std::vector<std::string> paths;
    for ( const auto &path : ParseMultiSelectResult( buffer.data() ) ) {
        paths.push_back( Utf8FromWideString( path ) );
    }
    return paths;
}

// 基于 GetSaveFileNameW 的保存对话框，覆盖已有文件时自动确认
std::string RunSaveFileDialog( HWND owner, const flutter::EncodableMap &args ) {
    const std::wstring title =
        WideFromUtf8String( GetStringArg( args, "title" ) );
    const std::wstring default_dir =
        WideFromUtf8String( GetStringArg( args, "defaultDir" ) );
    const std::wstring default_filename =
        WideFromUtf8String( GetStringArg( args, "defaultFilename" ) );
    const std::wstring filter = BuildFilterString( args );

    std::vector<wchar_t> buffer( kDialogPathBufferSize, L'\0' );
    const size_t copy_length =
        (std::min)( default_filename.size(), buffer.size() - 1 );
    std::copy( default_filename.begin(),
               default_filename.begin() + copy_length, buffer.begin() );

    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof( ofn );
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter.c_str();
    ofn.lpstrFile = buffer.data();
    ofn.nMaxFile = static_cast<DWORD>( buffer.size() );
    ofn.lpstrTitle = title.empty() ? nullptr : title.c_str();
    ofn.lpstrInitialDir = default_dir.empty() ? nullptr : default_dir.c_str();
    ofn.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST |
                OFN_NOCHANGEDIR;

    if ( !GetSaveFileNameW( &ofn ) ) {
        return {};
    }

    return Utf8FromWideString(
        TrimTrailingSeparator( std::wstring( buffer.data() ) ) );
}

// 基于 IFileDialog (FOS_PICKFOLDERS) 的文件夹选择对话框
std::string RunSelectFolderDialog( HWND owner,
                                   const flutter::EncodableMap &args ) {
    ComScope com;
    if ( !com.Ok() ) {
        return {};
    }

    IFileDialog *dialog = nullptr;
    HRESULT result = CoCreateInstance( CLSID_FileOpenDialog, nullptr,
                                       CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS( &dialog ) );
    if ( FAILED( result ) || !dialog ) {
        return {};
    }

    DWORD options = 0;
    if ( SUCCEEDED( dialog->GetOptions( &options ) ) ) {
        dialog->SetOptions( options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM |
                            FOS_PATHMUSTEXIST );
    }

    const std::wstring title =
        WideFromUtf8String( GetStringArg( args, "title" ) );
    if ( !title.empty() ) {
        dialog->SetTitle( title.c_str() );
    }

    const std::wstring default_dir =
        WideFromUtf8String( GetStringArg( args, "defaultDir" ) );
    if ( !default_dir.empty() ) {
        IShellItem *folder = nullptr;
        if ( SUCCEEDED( SHCreateItemFromParsingName(
                default_dir.c_str(), nullptr, IID_PPV_ARGS( &folder ) ) ) ) {
            dialog->SetFolder( folder );
            folder->Release();
        }
    }

    std::string path;
    if ( SUCCEEDED( dialog->Show( owner ) ) ) {
        IShellItem *item = nullptr;
        if ( SUCCEEDED( dialog->GetResult( &item ) ) && item ) {
            PWSTR display_name = nullptr;
            if ( SUCCEEDED( item->GetDisplayName( SIGDN_FILESYSPATH,
                                                  &display_name ) ) &&
                 display_name ) {
                path = Utf8FromWideString( TrimTrailingSeparator(
                    std::wstring( display_name ) ) );
                CoTaskMemFree( display_name );
            }
            item->Release();
        }
    }

    dialog->Release();
    return path;
}

// ── 系统已知目录 ──────────────────────────────────────────────

struct KnownFolderEntry {
    const char *key;
    const KNOWNFOLDERID *folder;
};

const KnownFolderEntry kKnownFolders[] = {
    { "desktop", &FOLDERID_Desktop },
    { "documents", &FOLDERID_Documents },
    { "downloads", &FOLDERID_Downloads },
    { "music", &FOLDERID_Music },
    { "pictures", &FOLDERID_Pictures },
    { "videos", &FOLDERID_Videos },
    { "home", &FOLDERID_Profile },
    { "appData", &FOLDERID_RoamingAppData },
    { "localAppData", &FOLDERID_LocalAppData },
    { "programData", &FOLDERID_ProgramData },
    { "public", &FOLDERID_Public },
    { "startup", &FOLDERID_Startup },
    { "programFiles", &FOLDERID_ProgramFiles },
    { "windows", &FOLDERID_Windows },
    { "system", &FOLDERID_System },
};

std::string KnownFolderPath( const std::string &key ) {
    if ( key == "temp" ) {
        std::vector<wchar_t> buffer( MAX_PATH + 1, L'\0' );
        const DWORD length = GetTempPathW(
            static_cast<DWORD>( buffer.size() ), buffer.data() );
        if ( length == 0 || length >= buffer.size() ) {
            return {};
        }
        return Utf8FromWideString( TrimTrailingSeparator(
            std::wstring( buffer.data(), length ) ) );
    }

    for ( const auto &entry : kKnownFolders ) {
        if ( key != entry.key ) {
            continue;
        }
        PWSTR path = nullptr;
        if ( FAILED( SHGetKnownFolderPath( *entry.folder, 0, nullptr, &path ) ) ||
             !path ) {
            return {};
        }
        std::string result = Utf8FromWideString(
            TrimTrailingSeparator( std::wstring( path ) ) );
        CoTaskMemFree( path );
        return result;
    }

    return {};
}

} // namespace

// ══════════════════════════════════════════════════════════════
//  生命周期
// ══════════════════════════════════════════════════════════════

// static
void SystemController::RegisterWithRegistrar(
    flutter::PluginRegistrarWindows *registrar ) {
    auto plugin = std::make_unique<SystemController>( registrar );
    registrar->AddPlugin( std::move( plugin ) );
}

SystemController::SystemController(
    flutter::PluginRegistrarWindows *registrar )
    : registrar_( registrar ) {
    channel_ = std::make_unique<flutter::MethodChannel<flutter::EncodableValue>>(
        registrar->messenger(), kMethodChannelName,
        &flutter::StandardMethodCodec::GetInstance() );
    channel_->SetMethodCallHandler(
        [this]( const flutter::MethodCall<flutter::EncodableValue> &call,
                std::unique_ptr<flutter::MethodResult<flutter::EncodableValue>>
                    result ) { HandleMethodCall( call, std::move( result ) ); } );
}

SystemController::~SystemController() {
    if ( channel_ ) {
        channel_->SetMethodCallHandler( nullptr );
    }
}

HWND SystemController::OwnerHwnd() const {
    if ( !registrar_ ) {
        return nullptr;
    }
    flutter::FlutterView *view = registrar_->GetView();
    if ( !view ) {
        return nullptr;
    }
    HWND view_hwnd = view->GetNativeWindow();
    if ( !view_hwnd ) {
        return nullptr;
    }
    HWND root = GetAncestor( view_hwnd, GA_ROOT );
    return root ? root : view_hwnd;
}

// ══════════════════════════════════════════════════════════════
//  方法调用分发
// ══════════════════════════════════════════════════════════════

void SystemController::HandleMethodCall(
    const flutter::MethodCall<flutter::EncodableValue> &call,
    std::unique_ptr<flutter::MethodResult<flutter::EncodableValue>> result ) {
    const std::string &method = call.method_name();

    static const flutter::EncodableMap kEmptyArgs;
    const flutter::EncodableMap *args = nullptr;
    if ( call.arguments() ) {
        args = std::get_if<flutter::EncodableMap>( call.arguments() );
    }
    const flutter::EncodableMap &map = args ? *args : kEmptyArgs;

    if ( method == "openFileDialog" ) {
        const std::vector<std::string> paths =
            RunOpenFileDialog( OwnerHwnd(), map );
        flutter::EncodableList list;
        list.reserve( paths.size() );
        for ( const auto &path : paths ) {
            list.emplace_back( path );
        }
        result->Success( flutter::EncodableValue( list ) );
        return;
    }
    if ( method == "saveFileDialog" ) {
        result->Success( flutter::EncodableValue(
            RunSaveFileDialog( OwnerHwnd(), map ) ) );
        return;
    }
    if ( method == "selectFolderDialog" ) {
        result->Success( flutter::EncodableValue(
            RunSelectFolderDialog( OwnerHwnd(), map ) ) );
        return;
    }
    if ( method == "getPath" ) {
        const std::string key = GetStringArg( map, "folder" );
        if ( key.empty() ) {
            result->Error( "invalid_folder", "缺少目录标识" );
            return;
        }
        const std::string path = KnownFolderPath( key );
        if ( path.empty() ) {
            result->Error( "not_found", "无法获取该目录路径" );
            return;
        }
        result->Success( flutter::EncodableValue( path ) );
        return;
    }
    if ( method == "getPaths" ) {
        flutter::EncodableMap paths;
        for ( const auto &entry : kKnownFolders ) {
            const std::string path = KnownFolderPath( entry.key );
            if ( !path.empty() ) {
                paths[flutter::EncodableValue( entry.key )] =
                    flutter::EncodableValue( path );
            }
        }
        const std::string temp = KnownFolderPath( "temp" );
        if ( !temp.empty() ) {
            paths[flutter::EncodableValue( "temp" )] =
                flutter::EncodableValue( temp );
        }
        result->Success( flutter::EncodableValue( paths ) );
        return;
    }

    result->NotImplemented();
}

} // namespace windows_plus