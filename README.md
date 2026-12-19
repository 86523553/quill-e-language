# Quill 异步日志支持库（易语言）

> **GitHub 开源地址：https://github.com/86523553/quill-e-language**
> 发布版下载：https://github.com/86523553/quill-e-language/releases
>
> 完全开源、不限制使用（Unlicense 公有领域）。

把 [Quill](https://github.com/odygrd/quill) v15.0.0 —— 一个 C++ 的高性能异步日志库 —— 封装成易语言支持库：
**20 条命令**、**一份静态库通吃 VC98 / VC2017 / VC2019 / VC2022 / VC2026 六种静态链接器**、**零第三方依赖**。

* 支持库：`dist\quill.fne`（动态编译用）
* 静态库：`dist\quill_static.lib`（静态编译用，只有一份，不按链接器分版本）
* 目标平台：x86 / ANSI(GBK) / 静态 CRT
* 生成程序的 DLL 依赖：只有 `KERNEL32.dll`、`USER32.dll`

## 特性

| 项 | 说明 |
| --- | --- |
| 异步写日志 | 业务线程只入队，后台线程落盘，不阻塞界面 |
| 多线程安全 | 8 线程 × 500 条并发实测，计数与日志行数完全一致 |
| 级别过滤 | `#跟踪` `#调试` `#信息` `#警告` `#错误` `#严重` `#关闭` 七级 |
| 双输出 | 文件 + 控制台，可分别开关（不允许同时关） |
| 按大小滚动 | 上限字节数 + 保留份数，超出自动切 `.1`、`.2`… |
| 自定义格式 | Quill 原生 `%(...)` 语法，如 `%(time) [%(log_level)] %(message)` |
| UTF-8 落盘 | 易语言侧传 GBK，库里转 UTF-8 写出，中文在 VS Code / 记事本正常 |
| 运行时统计 | `取统计` 一行文本给出写入/丢弃/文件/滚动/首末时间 |

## 下载（不想自己编译的话）

到 [Releases](https://github.com/86523553/quill-e-language/releases) 下 `Quill-ELib-v1.0-build20-install.zip`，
解压就是一个易语言安装目录形状的包：

```
Quill-ELib-v1.0-build20-install.zip
└─ Quill支持库-v1.0-build20\
   ├─ lib\quill.fne                  动态编译用
   ├─ static_lib\quill_static.lib    静态编译用
   ├─ 安装说明.txt
   └─ 测试\                          自带测试工程（可自己复跑）
      ├─ 多线程GUI测试.e             20 条命令逐条断言 + 8×500 并发
      ├─ 控制台输出测试.e            无窗口子系统，专测控制台输出
      ├─ 测试结果_*.txt              上次实测的断言明细
      └─ 日志样本\                   Quill 真实写出的日志（含滚动备份）
```

把这两个文件夹覆盖到易语言安装目录（如 `J:\e\`）就行。

## 安装

1. 把 `quill.fne` 复制到易语言安装目录的 `lib\`。
2. 把 `quill_static.lib` 复制到 `static_lib\`。
3. 重新打开易语言，在「支持库配置」里勾选「Quill 异步日志支持库」。

静态编译不需要额外配置，也不需要安装任何运行库或工具集。

## 调用示例

```e
.版本 2
.支持库 quill

.子程序 _启动子程序, 整数型
.局部变量 成功, 逻辑型

成功 ＝ 初始化 (“app.log”, , #信息, 假)
.如果真 (成功 ＝ 假)
    返回 (1)
.如果真结束

写信息 (“程序启动”)
设置文件滚动 (10485760, 5)
设置立即刷新 (假)

.计次循环首 (3, )
    写信息 (“循环日志”)
.计次循环尾 ()

刷新日志 ()
输出调试文本 (取统计 ())
关闭日志 ()
返回 (0)
```

## 命令清单

| # | 命令 | 返回值 | 参数 | 说明 |
| --- | --- | --- | --- | --- |
| 0 | 取版本 | 文本型 | — | 库版本 + Quill 版本 + 编译形态 |
| 1 | 初始化 | 逻辑型 | 4 | 日志文件名 / 目录 / 级别 / 控制台输出，可重复调用来重建 |
| 2 | 关闭日志 | 无 | — | 关闭日志器，之后写日志返回假 |
| 3 | 刷新日志 | 无 | — | 强制把队列里剩下的写盘 |
| 4 | 是否已初始化 | 逻辑型 | — | 与 `关闭日志` 配对使用 |
| 5 | 设置级别 | 逻辑型 | 1 | 0–6，超范围返回假；立即生效 |
| 6 | 取级别 | 整数型 | — | 当前级别 |
| 7 | 设置格式 | 逻辑型 | 1 | 空串 = 恢复默认格式 |
| 8 | 设置控制台输出 | 逻辑型 | 1 | 往进程 stdout 写一份（不创建控制台窗口） |
| 9 | 设置文件输出 | 逻辑型 | 1 | 与上一个不能同时关，否则返回假 |
| 10 | 设置文件滚动 | 逻辑型 | 2 | 单文件最大字节（0 = 不滚动）/ 保留份数 |
| 11 | 设置立即刷新 | 逻辑型 | 1 | 真 = 每条都落盘，假 = 批量落盘 |
| 12 | 写日志 | 逻辑型 | 2 | 级别 + 内容；级别 6 静默丢弃 |
| 13 | 写调试 | 无 | 1 | 级别 1 |
| 14 | 写信息 | 无 | 1 | 级别 2 |
| 15 | 写警告 | 无 | 1 | 级别 3 |
| 16 | 写错误 | 无 | 1 | 级别 4 |
| 17 | 写严重 | 无 | 1 | 级别 5 |
| 18 | 取统计 | 文本型 | — | 初始化状态 / 级别 / 写入 / 丢弃 / 文件 / 滚动 / 首末时间 |
| 19 | 取日志错误 | 文本型 | — | 上一条失败命令的原因 |

参数默认值：`初始化("app.log", "", 2, 真)`、`设置级别(2)`、`设置格式("")`、
`设置文件滚动(10485760, 5)`、`写日志(2, "")`。

常量：`#跟踪`=0 `#调试`=1 `#信息`=2 `#警告`=3 `#错误`=4 `#严重`=5 `#关闭`=6。

> **命名注意**：`关闭日志` / `刷新日志` / `取日志错误` 带“日志”后缀，是为了避开易语言系统核心支持库的
> 同名命令（`关闭`、`刷新`、`取错误信息`）—— 重名时调用会被劫持到核心库，表现为“调了没反应”。
> 逻辑型返回值一律返回 `1/0`，不要用 `到文本()` 判真假（它对任何非零都显示“真”）。

## 一份静态库为什么能通吃六个链接器

静态库是用 MSVC 19.x / C++17 编的，而 VC98 的链接器还活在 1998 年的 CRT 上。做法不是“编多个版本”，而是：

1. **所有 obj 用 `/Zl` 编译**，不写 `/DEFAULTLIB`，CRT 完全交给宿主（易语言 / 测试工程）决定；
2. **自带 CRT 兼容层**（`support\compat\`，8 个 obj，补 85 个 VC6 缺失符号，含 `__ftol2` 系列与 `_vsnprintf` 家族）；
3. **把会撞现代 CRT 的引用从源头掐掉**：时间换算改走 Win32 API、`_USE_STD_VECTOR_ALGORITHMS=0`、
   stdio 改成运行时 `GetProcAddress`；
4. **不定义 `operator new/delete`**，交给宿主 CRT（否则静态编译报 `LNK2005` 撞 `afxmem.obj`）；
5. **打包前抹掉 obj 的 `.drectve`**（`support\strip-drectve.ps1`），否则现代 cl 塞进去的 180+ 条
   `/FAILIFMISMATCH` 会让 VC98 的 LINK 6.0 刷几百条 `LNK4044`，易语言判定“支持库有问题”并中止链接。

细节和踩坑记录见 `docs\链接器兼容性.md`。

## 目录结构

```
opensource\
├─ README.md                 本文件
├─ LICENSE                   本封装层（支持库代码 + 兼容层）的 Unlicense（公有领域）
├─ LICENSE-Quill.txt         上游 Quill 的 MIT 许可
├─ dist\                     可直接使用的产物
│  ├─ quill.fne              32 位 DLL 版支持库
│  └─ quill_static.lib       静态库（一份通吃六个链接器）
├─ src\
│  ├─ quill.cc               上游 Quill 的编译单元（header-only 时可不编）
│  └─ include\quill\**       上游 Quill v15.0.0 头文件（MIT）
├─ support\
│  ├─ src\quill_lib.cpp      支持库全部实现（命令表 / 参数表 / 常量表 / 20 条命令）
│  ├─ compat\                CRT 兼容层（6 个 cpp + 2 个 asm + 弱符号头）
│  ├─ include\               放易语言 SDK 的 lib2.h（需自备，见下）
│  ├─ quill.def              导出表（GetNewInf / quill_ProcessNotifyLib）
│  ├─ build.ps1              一键构建：兼容层 → DLL → fne → 静态库
│  ├─ strip-drectve.ps1      抹平 obj 的 .drectve 段
│  ├─ patch-lib2.ps1         修补 SDK 的 lib2.h（去掉函数指针 typedef 的默认参数）
│  └─ test\static_link\      六链接器回归：调用方 fne_main.cpp + 一键脚本
├─ demo\
│  ├─ 多线程GUI测试.e        20 条命令全量断言 + 8×500 并发（静态/动态都能编）
│  ├─ 控制台输出测试.e       无窗口子系统的 stdout 捕获测试
│  ├─ build\                 已经编译好的测试程序，不装易语言也能直接跑
│  ├─ 测试结果_*.txt         程序自己写出的断言明细
│  └─ 日志样本\              Quill 真实写出的日志（含滚动备份 .1）
└─ docs\
   ├─ 命令清单.md            每条命令的参数、默认值、行为
   ├─ 链接器兼容性.md         六链接器原理与全部踩坑记录
   └─ 测试报告.md             全命令测试数据
```

`demo\build\` 里是编好的成品，**不用装易语言、也不用自己写测试源码**：

| 文件 | 怎么用 |
| --- | --- |
| `多线程GUI测试_静态编译.exe`（1,085,440 字节） | 双击就跑；加 `--auto` 自动跑完退出，退出码 0 = 全通过 |
| `多线程GUI测试_动态编译.exe`（23,040 字节） | 同上，但运行时需要 `quill.fne`（放同目录，或已装进易语言目录） |
| `控制台输出测试_静态编译.exe`（1,040,384 字节） | `xxx.exe > out.txt` 跑，看 stdout 里的日志行 |

跑完的结果写在 exe 同目录的 `测试结果.txt` 和 `quill_all_cmd.log`；断言明细可以和仓库里的 `demo\测试结果_*.txt` 对照。

## 从源码重建

前置条件：

* Windows + MSVC x86 工具集（`cl` / `ml` / `link` / `lib`），在 VS2022 14.36 与 VS2026 14.50 上验证过；
* 易语言 5.9 安装目录下的 `sdk\cpp\elib\lib2.h` —— **该头文件版权属易语言官方，本仓库不附带**，
  请自行复制到 `support\include\lib2.h`；
* PowerShell 7（`pwsh`）。

步骤：

```powershell
# 1. 把 SDK 头放进来，并修补它（SDK 原文件的函数指针 typedef 带默认参数，现代 cl 会报 C2383）
Copy-Item <易语言目录>\sdk\cpp\elib\lib2.h support\include\lib2.h
pwsh -File support\patch-lib2.ps1        # 幂等，会先备份为 lib2.h.orig

# 2. 改 support\build.ps1 第 35 行，换成你本机的 MSVC 环境初始化（如 vcvars32.bat 的等价 ps1）

# 3. 构建（产出到 dist\）
pwsh -File support\build.ps1 -Static

# 4. 自检：一份库喂给六个链接器，各链一次并真实调用 20 条命令
pwsh -File support\test\static_link\run_static_link_test.ps1

# 5. 安装到易语言
Copy-Item dist\quill.fne          <易语言目录>\lib\ -Force
Copy-Item dist\quill_static.lib   <易语言目录>\static_lib\ -Force
```

`-Static` 会额外产出 `quill_static.lib`；不加则只出 `quill.fne`。
`lib2.h` 与原版 `lib2.h.orig` 不要提交到公开仓库（版权归易语言官方）。

## 测试证据

| 测试 | 范围 | 结果 |
| --- | --- | --- |
| GUI 全命令（静态编译） | 20 条命令 / 29 项断言 / 8×500 并发 | 25 项通过，0 失败 |
| GUI 全命令（动态编译） | 同上 | 25 项通过，0 失败，与静态一致 |
| 控制台 sink（控制台子系统） | stdout 真捕获 | 5 个标记全出现，关闭期间那条正确缺席 |
| 六链接器独立回归 | VC98 / 2017 / 2019 / 2022 / 2022(14.36) / 2026 | 6/6 链接成功、20/20 断言、依赖仅 KERNEL32+USER32 |
| 包内从源码重建后再回归 | 只用本包内容 + SDK 的 lib2.h | 6/6 链接成功、20/20 断言（`support\test\static_link\` 可自行复跑） |

数据细节见 `docs\测试报告.md`；`demo\日志样本\` 里是程序真实写出的日志，可以直接打开看格式。

## 已知限制

1. **全局单日志器**：一套 `初始化` 配置全程序共用；需要多文件/多格式得再加句柄式命令。
2. 改格式 / 输出开关 / 滚动是“拆旧建新”，**换日志文件名必须重新 `初始化()`**。
3. 只支持按大小滚动，没有按天/按小时滚动。
4. 控制台输出写的是进程 stdout：**不会创建控制台窗口**。窗口程序（WinExe）默认 stdout 无效，
   这份输出会被丢弃（不影响文件日志）；被 `prog.exe > out.txt` 重定向时可以正常捕获。
5. VC6 路径下 Quill 的 per-thread 上下文不析构，进程结束时由系统回收，长时间运行无影响。

## 许可：完全开源，不限制使用

* 本封装层（`support\` 下的支持库代码与 CRT 兼容层、`demo\`、`docs\`、构建脚本）：
  **Unlicense / 公有领域**，见 `LICENSE` —— 随便用、随便改、随便商用、不署名也可以，没有任何限制。
* 上游 Quill v15.0.0：MIT，Copyright (c) 2020 - present, Odysseas Georgoudis，见 `LICENSE-Quill.txt`。
  这部分是原作者的授权，我们无权替它放弃，所以 `src\include\quill\**` 保留 MIT 声明（放仓库里、一起分发都允许）。
* 易语言 SDK 头 `lib2.h` 与易语言本体：版权归其权利人，本仓库不附带、不再分发。

## 更新记录

**build 20 r2（2026-12-19）** —— 修一个只在 VS2022 / VS2026 链接器上才暴露的致命错误：

```
libcmt.lib(ehvecdtr.obj) : error LNK2005: "void __stdcall `eh vector destructor iterator'(...)"
                           已经在 quill_static.lib(qv_compat_asm.obj) 中定义
libvcruntime.lib(trnsctrl.obj) : error LNK2005: ___CxxFrameHandler3
                           已经在 quill_static.lib(qv_compat_crt.obj) 中定义
xxx.exe : fatal error LNK1169: 找到一个或多个多重定义的符号
```

- **原因**：兼容层里为 VC6 预留的 `??_M`（`__eh vector destructor iterator`）和
  `___CxxFrameHandler3` 其实**从来没有人引用**（本库用 `/D_HAS_EXCEPTIONS=0` 编译，
  不产生异常表），可现代 CRT 自己会定义这两个符号。`quill_static.lib` 在链接命令里
  排在 CRT 前面，兼容层的 obj 一旦被别的符号拉进来，两边的定义就撞在一起。
  VC98 的 CRT 本来就没有这两个符号，所以只有新链接器报错。
- **改法**：删掉这两个多余定义（`support\compat\qv_compat_asm.asm`、
  `support\compat\qv_compat_crt.cpp`）。库里其余代码一行未改。
- **验证**：拿易语言真实静态编译产生的 `000.obj`，照抄它的完整链接命令行
  （`krnln_static.lib` + `spec_static.lib` + `quill_static.lib` + 系统 lib），
  分别换 VC98 / VC2017 / VC2019 / VC2022 / VS2022 / VS2026 六个 link.exe：
  **全部 0 错误**，产物分别 696,320 / 791,040 / 781,824 / 793,088 / 795,136 / 803,328 字节，
  运行正常，依赖仍只有 `KERNEL32.dll`、`USER32.dll`。
  库自带回归同样 6/6、20/20 断言通过。
- 产物：`quill_static.lib` 5,745,496 → **5,744,966 字节**；`quill.fne` 472,064 → **478,208 字节**。

