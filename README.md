# SUTO Firmware

[SUTEFOTO T40C](https://sutefoto.com/ProductDetail/10776644.html) RGB 摄影灯固件，基于 LE5010、LS SDK 1.1.0 和 FreeRTOS。

<img src="docs/images/device.png" alt="SUTEFOTO T40C RGB 摄影灯正反面" width="530">

## 界面

![固件界面总览](docs/images/ui-overview.png)

## 编译

环境：Windows、[PowerShell 7](https://github.com/PowerShell/PowerShell/releases)、[Python 3.12](https://www.python.org/downloads/release/python-31210/) 和 [Git](https://git-scm.com/download/win)。

### 1. 获取源码

克隆此项目

### 2. 安装 Arm GCC

下载 [Arm GCC 10.2.1（Windows ZIP）](https://developer.arm.com/-/media/Files/downloads/gnu-rm/10-2020q4/gcc-arm-none-eabi-10-2020-q4-major-win32.zip?revision=ffcaa06c-940d-4319-8d7e-d3070092d392&hash=474B77905A06C0E3653EDF5DA1C12FE8A19E8D19)，解压到项目根目录的 `toolchain/`，目录结构如下：

```text
SUTO_Firmware/
└── toolchain/
    └── gcc-arm-none-eabi-10-2020-q4-major/
        └── bin/
            └── arm-none-eabi-gcc.exe
```

在项目目录检查编译器：

```powershell
& .\toolchain\gcc-arm-none-eabi-10-2020-q4-major\bin\arm-none-eabi-gcc.exe --version
```

### 3. 安装 Python 依赖

```powershell
py -3.12 -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements.txt
```

### 4. 编译固件

使用仓库 `keys/` 中的签名密钥。

```powershell
pwsh -ExecutionPolicy Bypass -File .\build_ota.ps1
```

脚本执行编译、打包及固件测试，产物位于 `build/le501x/`：

| 文件 | 用途 |
| --- | --- |
| `suto_40c_flash_512k.bin`、`.hex` | 首次 SWD 安装的完整 512 KiB 镜像 |
| `suto_40c.ota.zip` | BLE 升级包 |
| `suto_40c.ota.bin` | 包含内嵌 Recovery 的 APP |
| `suto_recovery.bin` | 独立 Recovery |

## 烧录与升级

SWD 烧录使用 J-Link 和 LE501X Flash loader。完整镜像会初始化设备设置区域。

```powershell
.\build_and_flash.ps1 -Serial <J-Link序列号>
```

BLE 升级可从 APP 自动进入 Recovery：

```powershell
.\upgrade_ota.ps1 -Address <蓝牙地址>
```

启动顺序、分区和升级协议见 [OTA.md](OTA.md)。

## 主机测试

另需将 Windows 原生 GCC（MinGW-w64）的 `bin/` 加入 `PATH`。

```powershell
$env:PATH = "$PWD\.venv\Scripts;$PWD\toolchain\gcc-arm-none-eabi-10-2020-q4-major\bin;$env:PATH"
.\.venv\Scripts\scons.exe host-test
```

## GitHub Actions

推送至 `main`、提交 Pull Request 或手动运行 `Build firmware`，自动编译、测试并上传固件。在运行页面的 **Artifacts** 下载 `suto-40c`。
