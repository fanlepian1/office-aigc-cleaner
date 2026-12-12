# Office 文档标识清理

豆包等工具导出的 Word、PPT 和 Excel 文件，有时会在文档属性里多写一项 `AIGC`。这个 Windows 小工具可以批量删掉这一项，原文件照旧保留。

**[下载 Windows 64 位版](https://github.com/fanlepian1/office-aigc-cleaner/releases/latest/download/office-aigc-cleaner-win64.zip)**　解压后双击 `文档标识清理.exe`。不用安装 Office 或 WPS，文件在本机处理。

<img src="docs/window.png" alt="文档标识清理主窗口" width="620">

## 用法

把文件拖进窗口，等列表显示检测结果，点「开始清理」。可以一次拖入多个文件，也可以按 `Ctrl + O` 多选。

比如拖入 `周报.pptx`，默认会在旁边生成 `周报_已清理.pptx`。如果已经有同名副本，新文件会叫 `周报_已清理 (2).pptx`。点「查看副本」就能在资源管理器里找到它。

想把不同目录的文件集中到一起，在清理前点窗口下方的「更改」，选一个保存目录。

## 清理范围

程序检查文档包里的 `docProps/custom.xml`，只删除 `name` 等于 `AIGC` 的自定义属性，匹配时忽略大小写。其他属性照原样保留。正文、批注、幻灯片、单元格里写的「AIGC」都不会被删，页面上的水印也不会变。

「未发现标识」表示没找到这项属性，程序会跳过这个文件。这个结果不能用来判断文档是否由 AI 生成。

支持 `.docx`、`.pptx`、`.xlsx` 和带宏的 `.docm`、`.pptm`、`.xlsm`。旧版 `.doc`、`.ppt`、`.xls` 需要先用 Office 或 WPS 另存为新版格式。加密文件和带文档数字签名的文件会跳过。

## 自己编译

在 Windows 上装好 LLVM-MinGW、CMake 和 Ninja，在仓库根目录运行以下命令。

```powershell
cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

生成的程序在 `build/文档标识清理.exe`。界面用 Win32 和 GDI+ 写成。仓库里附了 [miniz 3.0.2](miniz/LICENSE) 和 [pugixml 1.15](pugixml/LICENSE.md) 的源码和许可文件。
