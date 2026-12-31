import 'package:flutter/services.dart';

/// 文件类型过滤器
///
/// [name] 为下拉框中的显示名，[spec] 为文件规格，
/// 如 `FileFilter(name: 'Image Files', spec: '*.png;*.jpg')`。
class FileFilter {
  const FileFilter({required this.name, required this.spec});

  /// 显示名
  final String name;

  /// 文件规格，多个后缀用分号分隔
  final String spec;

  Map<String, Object?> toMap() => <String, Object?>{'name': name, 'spec': spec};
}

/// 系统目录标识
///
/// 对应 Windows 的 Known Folder（`SHGetKnownFolderPath`），
/// 通过 [SystemController.getPath] 获取实际路径。
enum SystemFolder {
  /// 桌面
  desktop('desktop'),

  /// 文档
  documents('documents'),

  /// 下载
  downloads('downloads'),

  /// 音乐
  music('music'),

  /// 图片
  pictures('pictures'),

  /// 视频
  videos('videos'),

  /// 用户主目录
  home('home'),

  /// 漫游应用数据（%APPDATA%）
  appData('appData'),

  /// 本地应用数据（%LOCALAPPDATA%）
  localAppData('localAppData'),

  /// 程序公共数据（%PROGRAMDATA%）
  programData('programData'),

  /// 公共目录
  public('public'),

  /// 启动目录
  startup('startup'),

  /// 程序安装目录
  programFiles('programFiles'),

  /// Windows 目录
  windows('windows'),

  /// 系统目录（System32）
  system('system'),

  /// 临时目录
  temp('temp');

  const SystemFolder(this.key);

  /// 与原生侧约定的目录标识
  final String key;

  static SystemFolder? fromKey(String key) {
    for (final SystemFolder folder in values) {
      if (folder.key == key) {
        return folder;
      }
    }
    return null;
  }
}

/// 系统能力控制器
///
/// 提供文件 / 文件夹选择对话框与系统已知目录查询能力。
/// 仅 Windows 平台可用，其他平台调用会抛 [MissingPluginException]。
class SystemController {
  const SystemController._();

  static const MethodChannel _channel = MethodChannel('widget_system');

  /// 打开文件选择对话框
  ///
  /// 基于 Win32 `GetOpenFileNameW`，[multiSelect] 为 true 时支持多选。
  /// 返回选中文件路径列表，取消或失败时返回空列表。
  /// [filters] 为空时使用 `All Files (*.*)`。
  static Future<List<String>> openFileDialog({
    String title = '选择文件',
    String defaultDir = '',
    String defaultFilename = '',
    bool multiSelect = false,
    List<FileFilter> filters = const <FileFilter>[],
  }) async {
    final List<Object?>? paths = await _channel
        .invokeMethod<List<Object?>>('openFileDialog', <String, Object?>{
      'title': title,
      'defaultDir': defaultDir,
      'defaultFilename': defaultFilename,
      'multiSelect': multiSelect,
      'filters': filters.map((FileFilter filter) => filter.toMap()).toList(),
    });
    if (paths == null) {
      return <String>[];
    }
    return paths.whereType<String>().toList(growable: false);
  }

  /// 打开保存文件对话框
  ///
  /// 基于 Win32 `GetSaveFileNameW`，覆盖已有文件时自动弹出确认提示。
  /// 返回保存路径，取消或失败时返回 null。
  static Future<String?> saveFileDialog({
    String title = '保存文件',
    String defaultDir = '',
    String defaultFilename = '',
    List<FileFilter> filters = const <FileFilter>[],
  }) async {
    final String? path =
        await _channel.invokeMethod<String>('saveFileDialog', <String, Object?>{
      'title': title,
      'defaultDir': defaultDir,
      'defaultFilename': defaultFilename,
      'filters': filters.map((FileFilter filter) => filter.toMap()).toList(),
    });
    return (path == null || path.isEmpty) ? null : path;
  }

  /// 打开文件夹选择对话框
  ///
  /// 基于 Vista+ `IFileDialog`（`FOS_PICKFOLDERS`）。
  /// 返回选中文件夹路径，取消或失败时返回 null。
  static Future<String?> selectFolderDialog({
    String title = '选择文件夹',
    String defaultDir = '',
  }) async {
    final String? path = await _channel
        .invokeMethod<String>('selectFolderDialog', <String, Object?>{
      'title': title,
      'defaultDir': defaultDir,
    });
    return (path == null || path.isEmpty) ? null : path;
  }

  /// 获取指定系统目录的路径，失败时返回 null
  static Future<String?> getPath(SystemFolder folder) async {
    final String? path = await _channel.invokeMethod<String>(
        'getPath', <String, Object?>{'folder': folder.key});
    return (path == null || path.isEmpty) ? null : path;
  }

  /// 一次性获取所有可用的系统目录路径
  ///
  /// 无法解析的目录不会出现在结果中。
  static Future<Map<SystemFolder, String>> getPaths() async {
    final Map<Object?, Object?>? raw =
        await _channel.invokeMethod<Map<Object?, Object?>>('getPaths');
    final Map<SystemFolder, String> paths = <SystemFolder, String>{};
    if (raw == null) {
      return paths;
    }
    raw.forEach((Object? key, Object? value) {
      if (key is! String || value is! String || value.isEmpty) {
        return;
      }
      final SystemFolder? folder = SystemFolder.fromKey(key);
      if (folder != null) {
        paths[folder] = value;
      }
    });
    return paths;
  }
}
