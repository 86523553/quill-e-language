# 这个目录需要你补一个文件

`build.ps1` 里有一行 `/I$here\include`，编译 `quill_lib.cpp` 时靠它找到 `lib2.h` ——
即易语言官方 SDK 的 C++ 支持库头文件（定义 `MDATA_INF`、`EXPORTED_CMD_INFO` 等结构）。

该头文件版权属易语言官方，本仓库**不附带、不再分发**。请自行从易语言安装目录复制：

```
<易语言安装目录>\sdk\cpp\elib\lib2.h  ->  support\include\lib2.h
```

没有这个文件，`build.ps1` 第 2 步会报 `lib2.h: No such file or directory`。
只想用现成产物的话不需要编译，`dist\` 里已经是构建好的 `quill.fne` 和 `quill_static.lib`。
