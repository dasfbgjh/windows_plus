import 'package:flutter/material.dart';
import 'package:windows_plus/windows_plus.dart';

import '../common.dart';

/// 系统能力演示：文件/文件夹对话框与系统已知目录
class SystemPage extends StatefulWidget {
  const SystemPage({super.key});

  @override
  State<SystemPage> createState() => _SystemPageState();
}

class _SystemPageState extends State<SystemPage> with DemoLogMixin {
  String _version = '';
  List<String> _openedFiles = <String>[];
  String? _savedPath;
  String? _folderPath;
  Map<SystemFolder, String> _folders = <SystemFolder, String>{};
  String? _singlePath;

  static const Map<SystemFolder, String> _folderLabels = <SystemFolder, String>{
    SystemFolder.desktop: '桌面',
    SystemFolder.documents: '文档',
    SystemFolder.downloads: '下载',
    SystemFolder.music: '音乐',
    SystemFolder.pictures: '图片',
    SystemFolder.videos: '视频',
    SystemFolder.home: '用户主目录',
    SystemFolder.appData: '漫游应用数据',
    SystemFolder.localAppData: '本地应用数据',
    SystemFolder.programData: '程序公共数据',
    SystemFolder.public: '公共目录',
    SystemFolder.startup: '启动目录',
    SystemFolder.programFiles: '程序安装目录',
    SystemFolder.windows: 'Windows 目录',
    SystemFolder.system: '系统目录',
    SystemFolder.temp: '临时目录',
  };

  @override
  void initState() {
    super.initState();
    _loadVersion();
    _loadFolders();
  }

  Future<void> _loadVersion() async {
    try {
      final String? version = await WindowsPlus().getPlatformVersion();
      if (!mounted) {
        return;
      }
      setState(() => _version = version ?? '');
      log('getPlatformVersion() → $version');
    } catch (error) {
      log('getPlatformVersion() ✗ $error');
    }
  }

  Future<void> _loadFolders() async {
    try {
      final Map<SystemFolder, String> folders =
          await SystemController.getPaths();
      if (!mounted) {
        return;
      }
      setState(() => _folders = folders);
      log('getPaths() → 共 ${folders.length} 个目录');
    } catch (error) {
      log('getPaths() ✗ $error');
    }
  }

  Future<void> _openSingleFile() async {
    try {
      final List<String> files = await SystemController.openFileDialog(
        title: '选择一个文件',
        filters: const <FileFilter>[
          FileFilter(name: '图片', spec: '*.png;*.jpg;*.jpeg;*.ico'),
          FileFilter(name: '文本', spec: '*.txt;*.log'),
          FileFilter(name: '全部文件', spec: '*.*'),
        ],
      );
      if (!mounted) {
        return;
      }
      setState(() => _singlePath = files.isEmpty ? null : files.first);
      log('openFileDialog() → ${files.isEmpty ? '已取消' : files.join(' | ')}');
    } catch (error) {
      log('openFileDialog() ✗ $error');
    }
  }

  Future<void> _openMultiFiles() async {
    try {
      final List<String> files = await SystemController.openFileDialog(
        title: '选择多个文件（可多选）',
        multiSelect: true,
        filters: const <FileFilter>[
          FileFilter(name: '全部文件', spec: '*.*'),
        ],
      );
      if (!mounted) {
        return;
      }
      setState(() => _openedFiles = files);
      log('openFileDialog(multiSelect) → 选中 ${files.length} 个文件');
    } catch (error) {
      log('openFileDialog(multiSelect) ✗ $error');
    }
  }

  Future<void> _saveFile() async {
    try {
      final String? path = await SystemController.saveFileDialog(
        title: '保存演示文件',
        defaultFilename: 'windows_plus_demo.txt',
        filters: const <FileFilter>[
          FileFilter(name: '文本', spec: '*.txt'),
          FileFilter(name: '全部文件', spec: '*.*'),
        ],
      );
      if (!mounted) {
        return;
      }
      setState(() => _savedPath = path);
      log('saveFileDialog() → ${path ?? '已取消'}');
    } catch (error) {
      log('saveFileDialog() ✗ $error');
    }
  }

  Future<void> _selectFolder() async {
    try {
      final String? path = await SystemController.selectFolderDialog(
        title: '选择一个文件夹',
      );
      if (!mounted) {
        return;
      }
      setState(() => _folderPath = path);
      log('selectFolderDialog() → ${path ?? '已取消'}');
    } catch (error) {
      log('selectFolderDialog() ✗ $error');
    }
  }

  Future<void> _queryFolder(SystemFolder folder) async {
    try {
      final String? path = await SystemController.getPath(folder);
      log('getPath(${_folderLabels[folder]}) → ${path ?? 'null'}');
      if (path != null) {
        setState(() => _folders = <SystemFolder, String>{
              ..._folders,
              folder: path,
            });
      }
    } catch (error) {
      log('getPath($folder) ✗ $error');
    }
  }

  Map<String, String> get _folderInfo => <String, String>{
        for (final SystemFolder folder in SystemFolder.values)
          if (_folders[folder] != null)
            _folderLabels[folder] ?? folder.name: _folders[folder]!,
      };

  Map<String, String> get _resultInfo => <String, String>{
        if (_version.isNotEmpty) '平台版本': _version,
        if (_singlePath != null) '单选结果': _singlePath!,
        if (_openedFiles.isNotEmpty) '多选结果': _openedFiles.join('\n'),
        if (_savedPath != null) '保存路径': _savedPath!,
        if (_folderPath != null) '文件夹': _folderPath!,
      };

  @override
  Widget build(BuildContext context) {
    return DemoPage(
      logLines: logs,
      onClearLog: clearLogs,
      children: <Widget>[
        DemoSection(
          title: '系统对话框',
          subtitle: 'GetOpenFileNameW / GetSaveFileNameW / IFileDialog',
          children: <Widget>[
            DemoAction(
              label: '选择单个文件',
              icon: Icons.insert_drive_file_outlined,
              onPressed: _openSingleFile,
            ),
            DemoAction(
              label: '选择多个文件',
              icon: Icons.file_copy_outlined,
              onPressed: _openMultiFiles,
            ),
            DemoAction(
              label: '保存文件',
              icon: Icons.save_outlined,
              onPressed: _saveFile,
            ),
            DemoAction(
              label: '选择文件夹',
              icon: Icons.folder_outlined,
              onPressed: _selectFolder,
            ),
          ],
        ),
        if (_resultInfo.isNotEmpty) ...<Widget>[
          DemoInfo(entries: _resultInfo),
          const SizedBox(height: 10),
        ],
        DemoSection(
          title: '系统目录',
          subtitle: 'SHGetKnownFolderPath，共 ${SystemFolder.values.length} 个标识',
          children: <Widget>[
            DemoAction(
              label: '刷新全部目录',
              icon: Icons.refresh,
              onPressed: _loadFolders,
            ),
            DemoAction(
              label: '桌面',
              onPressed: () => _queryFolder(SystemFolder.desktop),
            ),
            DemoAction(
              label: '下载',
              onPressed: () => _queryFolder(SystemFolder.downloads),
            ),
            DemoAction(
              label: '文档',
              onPressed: () => _queryFolder(SystemFolder.documents),
            ),
            DemoAction(
              label: '临时目录',
              onPressed: () => _queryFolder(SystemFolder.temp),
            ),
            DemoAction(
              label: '程序安装目录',
              onPressed: () => _queryFolder(SystemFolder.programFiles),
            ),
          ],
        ),
        if (_folderInfo.isNotEmpty) DemoInfo(entries: _folderInfo),
        const SizedBox(height: 10),
      ],
    );
  }
}
