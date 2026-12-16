#!/usr/bin/env bash
# Builds "VEXX Launcher.exe" with the C# compiler that ships with Windows.
set -euo pipefail
cd "$(dirname "$0")"
N=/c/Windows/Microsoft.NET/Framework64/v4.0.30319
MSYS_NO_PATHCONV=1 "$N/csc.exe" /nologo /codepage:65001 /target:winexe /optimize+ "/out:..\\VEXX Launcher.exe" /win32icon:vexx.ico \
  /resource:Window.xaml /resource:scene.jpg "/lib:$(cygpath -w $N/WPF)" /r:PresentationCore.dll /r:PresentationFramework.dll /r:WindowsBase.dll \
  /r:System.Xaml.dll /r:System.IO.Compression.dll /r:System.IO.Compression.FileSystem.dll Launcher.cs
