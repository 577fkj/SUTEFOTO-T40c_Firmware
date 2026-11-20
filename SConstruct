# SUTU 40C（LE5010）构建，与官方例程同一套开发方式（sdk/examples/ble/ble_dis_freertos）：
#   SConstruct → sdk/soc/SConscript → app_build → plf_build/plf_postaction。
# 用法（构建前把工具链 bin 与 .venv/Scripts 放进 PATH，build_ota.ps1 已代做）：
#   scons            = scons fw：固件 + 官方后处理 + 512K 完整镜像，产物在 build/le501x/
#   scons fw-test    ：firmware_adaptation / verify_image / flash_image_check
#   scons host       ：主机自检可执行（tools/*_check.c，本机 gcc），产物在 build/host/
#   scons host-test  ：编译并运行全部主机自检与 Python 核对脚本
# 工程差异集中在 src/ 与根目录构建配置；sdk/ 源文件保持原样。
# 空 SDK_PORT 只用于启用既有 SDK 工程钩子中的严格告警和源清单增删，不做文件替换。
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(Dir('#').abspath)
SDK_ROOT = ROOT / 'sdk'
PYTHON = sys.executable
FW_DIR = ROOT / 'build' / 'le501x'
HOST_DIR = ROOT / 'build' / 'host'
RECOVERY_VERSION = ARGUMENTS.get('recovery_version', 'auto')
if RECOVERY_VERSION != 'auto' and not 0 <= int(RECOVERY_VERSION, 0) <= 0xffffffff:
    raise ValueError('recovery_version must fit in uint32')
APP_SIZE_LIMIT = 0x36000        # OTA 接受的新固件上限

# sdk/ 保持原样。项目适配位于 src/，不再保留 SDK 源文件覆盖清单。

# ---------------------------------------------------------------- 固件：官方 app_build 流程
env = Environment(ENV=os.environ)
env['SDK_ROOT'] = Dir('sdk')
env.SConscript(env['SDK_ROOT'].File('soc/SConscript'), exports=['env'])
# U12：原固件把日志整体编译掉、没有 RTT。log.h 不经过 sdk_config.h，只能用编译宏给，
# 做法同 SDK 自己的 bootloader/boot_ram/le501x/SConstruct；经官方 flags 机制 MergeFlags。
env.MergeFlags('-DGLOBAL_OUTPUT_LVL=0 -DLOG_BACKEND=0')
env.MergeFlags('-DGLOBAL_OUTPUT_LVL=0 -DLOG_BACKEND=0')
env['SDK_PORT'] = {}  # 仅启用既有工程钩子；没有任何 SDK 源文件替换
env['SDK_EXCLUDE'] = ['$SDK_ROOT/module/debug/ls_dbg.c']  # ls_assert 由 src/bsp/bsp_dbg.c 提供（U12）
env['SDK_EXTRA'] = ['$SDK_ROOT/module/micro-ecc/uECC.c']
env['LINKSCRIPT'] = File('src/config/app.ld')
env['SDK_EXTRA_INC'] = ['sdk/module/micro-ecc']  # 应用层 -isystem 附加，排在 SDK 目录之后

# 应用源：分层 glob（app → ble/third_party → drivers → bsp），main.c 在最后（§3.2/§3.3）。
app_src = []
for d in ('src/app', 'src/ble', 'src/drivers', 'src/bsp'):
    app_src += sorted(str(p.relative_to(ROOT)).replace(os.sep, '/')
                      for p in (ROOT / d).rglob('*.c'))
app_src += ['src/recovery/recovery_sync.c',
            'src/recovery/boot/bsp_boot.c', 'src/recovery/boot/bsp_boot_hw.c',
            'src/recovery/ota/pub_key.c', 'src/main.c', 'src/recovery/recovery_blob.S']
# 仅工程自有应用逻辑参与 LTO。SDK 的 ROM_SYMBOL/weak 占位实现必须在链接期由
# libfw.o 的绝对符号覆盖；LCD/SPI/PWM 等硬件驱动也保持普通 -Os，避免内联改变设备时序。
# LCD/SPI/PWM 等外设由 libfw 与驱动共同控制；显示链路单独退出 LTO，便于隔离优化引入的时序问题。
env['APP_NO_LTO_PATHS'] = ['/src/app/ui/', '/src/bsp/', '/src/recovery/boot/',
                          '/src/drivers/lcd/', '/src/app/app_tasks.c']
env['APP_EXTRA_CCFLAGS'] = ' -flto'
env.Append(LINKFLAGS=' -flto -Wl,--undefined=xTaskCreateStatic -Wl,--undefined=get_lsi_cnt_val')
# --wrap 产生的 __real_* 引用对 LTO 不可见，上面显式保留被包装的真实符号。
env.app_build('suto_40c', app_src, ['src', 'src/config'], rtos='freertos')
env.Command(str(FW_DIR / 'suto_40c.ota.bin'), str(FW_DIR / 'suto_40c.elf'),
            '$OBJCOPY -O binary $SOURCE $TARGET')
# The Info Page points the unchanged official SBL at resident Recovery.
env['APP_IMAGE_BASE'] = 0x1806C000
env.Append(CPPPATH=['sdk/module/micro-ecc'])    # SDK 侧随 uECC.c 加入，排在 SDK 目录之后
# 原固件用到 sin/cos（0x18049520 / 0x18041E84），官方例程不链接 libm；
# app_build 之后追加，使 -lm 排在 libfw.o 之后（与官方链接选项的相对先后不变）。
env.Append(LIBS=['m'])
# 项目侧适配入口：BLE 栈扩展，以及 LSI 校准在启动/唤醒后使用 ADTIM1。
for symbol in (
    'xTaskCreateStatic', 'io_init',
    'rco_freq_counting_config', 'rco_freq_counting_start',
    'lsi_freq_update_and_hs_to_lpcycles', 'us_to_lpcycles',
    'lpcycles_to_hus', 'get_lsi_cnt_val',
):
    env.MergeFlags(f'-Wl,--wrap={symbol}')

# Recovery has its own SDK objects and no dependency on APP or its embedded copy.
rec = Environment(ENV=os.environ)
rec['SDK_ROOT'] = Dir('sdk')
rec.SConscript(rec['SDK_ROOT'].File('soc/SConscript'), exports={'env': rec})
rec.MergeFlags('-DGLOBAL_OUTPUT_LVL=0 -DLOG_BACKEND=0')
rec['SDK_PORT'] = {}
rec['SDK_EXCLUDE'] = ['$SDK_ROOT/module/debug/ls_dbg.c']
rec['SDK_EXTRA'] = ['$SDK_ROOT/module/micro-ecc/uECC.c']
rec['SDK_EXTRA_INC'] = ['sdk/module/micro-ecc']
rec['LINKSCRIPT'] = File('src/recovery/recovery.ld')
# Isolate even identical SDK source paths from the APP's RTOS compilation.
def recovery_sources(self, sources):
    result = []
    for source in sources:
        path = os.path.relpath(self.subst(source), ROOT)
        dest = os.path.join('build/recovery', path)
        self.VariantDir(os.path.dirname(dest), os.path.dirname(path), duplicate=0)
        result.append(dest)
    return result
rec.AddMethod(recovery_sources, 'variant_dir_source')
rec_src = ['src/recovery/main.c',
           'src/recovery/boot/bsp_boot.c', 'src/recovery/boot/bsp_boot_hw.c', 'src/bsp/bsp_sys.c', 'src/bsp/bsp_dbg.c',
           'src/bsp/bsp_platform.c', 'src/bsp/bsp_dma.c', 'src/bsp/bsp_gpio.c', 'src/bsp/bsp_pwm.c', 'src/bsp/bsp_spi.c',
           'src/bsp/bsp_identity.c',
           'src/drivers/lcd/lcd_st7735.c',
           'src/drivers/lcd/lcd_gfx.c', 'src/drivers/lcd/lcd_font.c']
rec_src += sorted(str(p).replace(os.sep, '/') for p in Path('src/recovery/ota').glob('*.c'))
rec_src += ['src/third_party/tiny_aes/aes.c']
recovery = rec.image_build('suto_recovery', rec_src, ['src', 'src/config'], ble=True)
for symbol in ('io_init', 'rco_freq_counting_config', 'rco_freq_counting_start',
               'lsi_freq_update_and_hs_to_lpcycles', 'us_to_lpcycles', 'lpcycles_to_hus', 'get_lsi_cnt_val'):
    rec.MergeFlags(f'-Wl,--wrap={symbol}')
rec.MergeFlags('-Wl,--undefined=get_lsi_cnt_val')
rec.Append(CPPPATH=['sdk/module/micro-ecc'])
rec.AddPostAction(recovery, Action('$OBJDUMP -d -z -x $TARGET > ${TARGET.base}.asm'))
raw_recovery = rec.Command(str(FW_DIR / 'suto_recovery.raw.bin'), recovery,
                           '$OBJCOPY -O binary $SOURCE $TARGET')
recovery_bin = rec.Command(str(FW_DIR / 'suto_recovery.bin'),
                          [raw_recovery, 'tools/make_recovery.py', 'tools/firmware_layout.py',
                           'src/config/flash_layout.h'],
                          f'"{PYTHON}" tools/make_recovery.py $SOURCE $TARGET '
                          + str(RECOVERY_VERSION))
env.Depends(str(FW_DIR / 'src/recovery/recovery_blob.o'), recovery_bin)

# 官方 plf_postaction 之外的工程补充：打印体积、应用区上限检查、512K 完整镜像。
def check_app_size(target, source, env):
    used = (FW_DIR / 'suto_40c.ota.bin').stat().st_size
    print(f'APP 镜像（含 Recovery 与填充）：{used} / {APP_SIZE_LIMIT} 字节（{used * 100 / APP_SIZE_LIMIT:.1f}%），'
          f'剩余 {APP_SIZE_LIMIT - used} 字节')
    if used > APP_SIZE_LIMIT:
        print(f'应用 {used} 字节超过 OTA 可接受的上限 {APP_SIZE_LIMIT}')
        return 1
    return 0

# 体积打印挂在 production.hex 之后：官方后处理五步保持原顺序，size 与 512K 镜像依次追加在最后。
env.AddPostAction(str(FW_DIR / 'suto_40c_production.hex'),
                  Action('arm-none-eabi-size ' + str(FW_DIR / 'suto_40c.elf')))
env.AddPostAction(str(FW_DIR / 'suto_40c.ota.bin'), Action(check_app_size, None))
# info_sbl.hex 只依赖 bram.bin，调度上可能先于 .hex 构建；补一条依赖让后处理顺序与官方一致。
env.Depends(str(FW_DIR / 'info_sbl.hex'), str(FW_DIR / 'suto_40c.hex'))
flash = env.Command([str(FW_DIR / 'suto_40c_flash_512k.bin'), str(FW_DIR / 'suto_40c_flash_512k.hex')],
                    [str(FW_DIR / 'suto_40c_production.hex'), str(FW_DIR / 'suto_40c.ota.bin'), recovery_bin,
                     'tools/make_flash_image.py', 'tools/firmware_layout.py', 'tools/ota_package.py',
                     'keys/signing_key.pem', 'keys/verifying_key.pem', 'src/config/flash_layout.h'],
                    f'python {ROOT}/tools/make_flash_image.py '
                    f'{FW_DIR}/suto_40c_production.hex {FW_DIR}/suto_40c_flash_512k.bin '
                    f'{FW_DIR}/suto_40c_flash_512k.hex {FW_DIR}/suto_40c.ota.bin {FW_DIR}/suto_recovery.bin')
ota_zip = env.Command(str(FW_DIR / 'suto_40c.ota.zip'),
                      [str(FW_DIR / 'suto_40c.ota.bin'), 'tools/ota_package.py',
                       'tools/firmware_layout.py', 'keys/signing_key.pem', 'keys/verifying_key.pem'],
                      f'"{PYTHON}" tools/ota_package.py package $SOURCE $TARGET')
Alias('fw', [str(FW_DIR / 'suto_40c.elf'), recovery_bin, flash, ota_zip])
Default('fw')

# ---------------------------------------------------------------- 测试执行辅助
def run_commands(title, commands):
    def run(target, source, env):
        print(f'==== {title} ====')
        for name, cmd in commands:
            print(f'---- {name}')
            result = subprocess.run(cmd, cwd=ROOT)
            if result.returncode:
                print(f'{name} 失败（{result.returncode}）')
                return result.returncode
        print(f'{title}：全部通过')
        return 0
    return run

fw_tests = [
    ('verify_image_check', [PYTHON, str(ROOT / 'tools' / 'verify_image_check.py')]),
    ('firmware_adaptation', [PYTHON, str(ROOT / 'tools' / 'firmware_adaptation_check.py'), str(ROOT)]),
    ('verify_image', [PYTHON, str(ROOT / 'tools' / 'verify_image.py'),
                      str(FW_DIR / 'suto_40c_flash_512k.bin'), str(FW_DIR / 'suto_40c_flash_512k.hex'),
                      str(FW_DIR / 'suto_40c_production.hex'), str(FW_DIR / 'suto_40c.ota.bin'), str(APP_SIZE_LIMIT)]),
    ('flash_image_check', [PYTHON, str(ROOT / 'tools' / 'flash_image_check.py')]),
]
# 测试目标用 Command + AlwaysBuild：每次调用都执行，不随依赖 up-to-date 而跳过。
fw_test_node = env.Command('fw-test', 'fw', run_commands('fw-test', fw_tests))
AlwaysBuild(fw_test_node)

# ---------------------------------------------------------------- 主机自检（本机 gcc，工程特有，官方无对应例程）
def host_environment():
    return Environment(
        tools=['gcc', 'gnulink'], ENV=os.environ,  # 完整环境：gcc 需要 TMP/TEMP 写临时文件
        CC='gcc', PROGSUFFIX='.exe',
        CCFLAGS='-Wall -Wextra -Werror -UNDEBUG',  # 自检在 Release 下也执行 assert
        CPPPATH=[str(ROOT / 'src'), str(ROOT / 'tools')],
        LIBS=['m'],
    )

# 各自检的额外头文件目录（src/ 前缀相对工程根，其余相对 SDK）。
HOST_EXTRA_INC = {
    'ble_switch_check': ['module/ble', 'module/ble/prf', 'module/debug', 'module/common',
                         'module/static_buffer', 'soc'],
    'app_main_check': ['src/config', 'module/ble', 'module/ble/prf', 'module/debug',
                       'peripheral/api', 'peripheral/inc', 'rtos/freertos/include', 'soc',
                       'soc/arm_cm/le501x', 'soc/arm_cm/le501x/integration'],
    'encoder_check': ['src/config', 'soc/arm_cm/le501x/integration', 'soc/arm_cm/le501x',
                      'soc/arm_cm/cmsis'],
    'app_flow_check': ['module/debug', 'rtos/freertos/include'],
    'ota_server_check': ['rtos/freertos/include', 'module/ble', 'module/ble/prf',
                         'soc/arm_cm/le501x', 'soc', 'src/config'],
}
for name in ('power_mgr_check', 'pd_frame_check', 'pd_link_check', 'fx_task_check',
             'pd_task_check', 'app_event_check', 'input_check'):
    HOST_EXTRA_INC[name] = ['rtos/freertos/include']
for name in ('ota_ctrl_check', 'ota_data_check', 'ota_verify_check', 'ota_roundtrip_check'):
    HOST_EXTRA_INC[name] = ['module/ble', 'module/ble/prf', 'module/settings', 'module/debug',
                            'peripheral/api', 'module/micro-ecc', 'module/tinycrypt/lib/include']

HOST_EXTRA_INC['boot_recovery_check'] = HOST_EXTRA_INC['ota_verify_check'] + ['module/common']
HOST_EXTRA_INC['recovery_ble_check'] = HOST_EXTRA_INC['app_main_check'] + ['module/tinycrypt/lib/include']
HOST_EXTRA_INC['ble_switch_check'] += ['peripheral/api', 'module/tinycrypt/lib/include']
HOST_EXTRA_INC['ble_task_stack_check'] = ['rtos/freertos/include']
for name in ('bsp_gpio_check', 'bsp_uart_check', 'bsp_spi_check', 'bsp_dma_check', 'bsp_adc_check', 'bsp_platform_check'):
    HOST_EXTRA_INC[name] = ['src/config', 'peripheral/api', 'peripheral/inc', 'soc',
                            'soc/arm_cm/le501x', 'soc/arm_cm/le501x/integration']
HOST_EXTRA_INC['bsp_platform_check'] += ['module/common', 'module/debug']
HOST_EXTRA_INC['bsp_sys_check'] = HOST_EXTRA_INC['app_main_check']

OTA_HOST_SDK_SRC = ['module/micro-ecc/uECC.c', 'module/tinycrypt/lib/source/sha256.c',
                    'module/tinycrypt/lib/source/utils.c']

# 每次测试临时生成 P-256 密钥；仅把镜像、签名、公钥、独立摘要交给自检，不落盘私钥。
OTA_VERIFY_PYTHON = r'''
import sys
from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory
from subprocess import run
from ecdsa import SigningKey, NIST256p

image = bytes((i * 7 + 0x5A) & 0xFF for i in range(641))
key = SigningKey.generate(curve=NIST256p)
signature = key.sign_deterministic(image, hashfunc=sha256)
changed = bytearray(image)
changed[100] ^= 1
with TemporaryDirectory() as directory:
    vectors = Path(directory) / "vectors.bin"
    vectors.write_bytes(image + sha256(image).digest() + signature +
                       key.verifying_key.to_string() + sha256(changed).digest() +
                       sha256(b"").digest())
    sys.exit(run([sys.argv[1], str(vectors)]).returncode)
'''

def build_host():
    env = host_environment()
    # OTA 验签自检另外编入 micro-ecc 与 tinycrypt 源码（SDK 源码不按 -Wextra -Werror 要求，
    # 单独关掉告警）；两个自检共享同一组对象，只建一次。
    sdk_e = env.Clone()
    sdk_e.Append(CCFLAGS=' -w')
    sdk_e.Append(CPPPATH=[str(SDK_ROOT / d) for d in HOST_EXTRA_INC['ota_verify_check']])
    ota_sdk_objs = [sdk_e.Object(str(HOST_DIR / 'sdk_obj' / Path(f).with_suffix('.o')),
                                 str(SDK_ROOT / f)) for f in OTA_HOST_SDK_SRC]
    sbl_copy = env.Command(str(HOST_DIR / 'sbl_copy.inc'),
        ['sdk/bootloader/boot_ram/le501x/boot_ram_le501x.c', 'tools/extract_sbl_copy.py'],
        f'"{PYTHON}" tools/extract_sbl_copy.py $SOURCE $TARGET')
    exes = {}
    for src in sorted((ROOT / 'tools').glob('*_check.c')):
        name = src.stem
        e = env.Clone()
        for d in HOST_EXTRA_INC.get(name, []):
            e.Append(CPPPATH=[str(ROOT / d if d.startswith('src') else SDK_ROOT / d)])
        if name == 'recovery_ble_check':
            # Exercise the Recovery entrypoint and BLE callbacks with optimization.
            e.Append(CCFLAGS=' -Os')
        if name == 'boot_recovery_check':
            e.Append(CPPPATH=[str(HOST_DIR)])
        sources = [e.Object(str(HOST_DIR / 'obj' / (name + '.o')), str(src))]
        if name == 'boot_recovery_check':
            e.Depends(sources, sbl_copy)
        if name in ('ota_verify_check', 'ota_roundtrip_check', 'boot_recovery_check'):
            sources += ota_sdk_objs
        if name in ('ble_switch_check', 'recovery_ble_check'):
            sources += ota_sdk_objs[1:] # Identity derivation uses the existing SDK SHA-256.
        exes[name] = e.Program(str(HOST_DIR / name), sources)
    return exes

def host_test_commands(exes):
    commands = []
    for name, nodes in exes.items():
        if name in ('ota_verify_check', 'ota_roundtrip_check', 'boot_recovery_check'):
            continue    # 分别由 ota_verify 包装与 ota_tools_check.py 驱动
        commands.append((name, [str(nodes[0].abspath)]))
    if 'boot_recovery_check' in exes:
        commands.append(('boot_recovery_check', [PYTHON, str(ROOT / 'tools/recovery_check.py'),
                                                str(exes['boot_recovery_check'][0].abspath)]))
    if 'ota_verify_check' in exes:
        commands.append(('ota_verify_check',
                         [PYTHON, '-I', '-c', OTA_VERIFY_PYTHON, str(exes['ota_verify_check'][0].abspath)]))
    if 'ota_roundtrip_check' in exes:
        commands.append(('ota_tools_check',
                         [PYTHON, str(ROOT / 'tools' / 'ota_tools_check.py'),
                          str(exes['ota_roundtrip_check'][0].abspath)]))
    commands += [
        ('check_layers', [PYTHON, str(ROOT / 'tools' / 'check_layers.py'), str(ROOT / 'src'), str(SDK_ROOT)]),
        ('check_layers_selftest', [PYTHON, str(ROOT / 'tools' / 'check_layers.py'), '--selftest', str(SDK_ROOT)]),
    ]
    if (ROOT / 'tools' / 'build_and_flash_check.ps1').exists():
        commands.append(('build_and_flash_check',
                         ['powershell.exe', '-NoProfile', '-ExecutionPolicy', 'Bypass',
                          '-File', str(ROOT / 'tools' / 'build_and_flash_check.ps1')]))
    return commands

host_exes = build_host()
host_nodes = [n for nodes in host_exes.values() for n in nodes]
Alias('host', host_nodes)
host_test_node = env.Command('host-test', host_nodes, run_commands('host-test', host_test_commands(host_exes)))
AlwaysBuild(host_test_node)
