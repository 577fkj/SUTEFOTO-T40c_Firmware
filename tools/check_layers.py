"""扫描 src/** 的 #include，检查 TODO.md §3.3 的规则 1–3。

用法：check_layers.py <src 目录> [<SDK 根目录>]      检查
      check_layers.py --selftest [<SDK 根目录>]       自检
SDK 根目录缺省为工程内的 `sdk/`（完整 SDK 副本）。

规则 1：依赖方向 config → bsp → drivers → app → main.c，config → bsp → ble → app；drivers 与 ble 互不引用。
        recovery 独立于 app/ble；APP 可调用 recovery，bsp 仅可引用其 boot/ 接口。
规则 2：SDK 外设 HAL 头文件只出现在 bsp/、recovery/boot/（recovery/ota 另可用 spi_flash.h）；协议栈头文件只出现在 ble/、recovery/ 和 main.c
        （F02：main.c 自己调 ble_init / *_manager_init，所以它也要 ls_ble.h）。
规则 3：FreeRTOS 头文件只出现在 app/、main.c、recovery/ota/ota_server.c。
三类头文件按 SDK 目录的实际内容判定（下面的 *_DIRS），不是固定的名字表。
"""
import re
import sys
import tempfile
from pathlib import Path

# 每层可以 include 哪些层的头文件（自己这层总是可以）
ALLOWED = {
    "config": set(),
    "bsp": {"config"},
    "drivers": {"config", "bsp"},
    "third_party": set(),
    "ble": {"config", "bsp", "third_party"},
    "app": {"config", "bsp", "drivers", "ble", "recovery"},
    "recovery": {"config", "bsp", "drivers", "third_party"},
    "main.c": {"config", "bsp", "drivers", "ble", "app", "recovery"},
}
# 相对 SDK 根目录；每个目录下的 *.h（不递归）归入对应的一类
HAL_DIRS = ("peripheral/api", "peripheral/inc", "soc/arm_cm/le501x/integration", "module/tinyfs")
STACK_DIRS = ("module/ble", "module/ble/prf")
RTOS_DIRS = ("rtos/freertos/include",)
RTOS_EXTRA = {"portmacro.h"}            # 在 soc/arm_cm/le501x 下，与 platform.h 等同目录，单列
OTA_HAL_HEADERS = {"spi_flash.h"}       # §3.3 规则 2：recovery/ota 可直接用（ota_settings.h 不在 HAL 目录里）
DEFAULT_SDK = Path(__file__).resolve().parents[1] / "sdk"
INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.M)


def sdk_headers(sdk, dirs):
    names = set()
    for d in dirs:
        found = {h.name for h in Path(sdk, d).glob("*.h")}
        if not found:
            sys.exit(f"check_layers：SDK 目录 {Path(sdk, d)} 不存在或没有头文件，无法判定规则 2/3")
        names |= found
    return names


def check(src, sdk=DEFAULT_SDK):
    src = Path(src)
    hal, stack = sdk_headers(sdk, HAL_DIRS), sdk_headers(sdk, STACK_DIRS)
    rtos = sdk_headers(sdk, RTOS_DIRS) | RTOS_EXTRA
    files = [p for p in src.rglob("*") if p.suffix in (".c", ".h")]
    by_name = {}
    for p in files:
        by_name.setdefault(p.name, []).append(p)
    errors = []
    for f in files:
        rel = f.relative_to(src).as_posix()
        layer = rel.split("/")[0]
        if layer not in ALLOWED:
            errors.append(f"{rel}: 不属于任何层（src 下只能有 {', '.join(ALLOWED)}）")
            continue
        for inc in INCLUDE.findall(f.read_text(encoding="utf-8", errors="replace")):
            name = inc.split("/")[-1]
            # 规则 1：能在 src 里找到的头文件按所在层判断
            for base in (f.parent, src, src / "config"):
                if (base / inc).is_file():
                    targets = [base / inc]
                    break
            else:
                targets = by_name.get(name, [])
            for t in targets:
                dep = t.resolve().relative_to(src.resolve()).as_posix().split("/")[0]
                boot_api = layer == "bsp" and t.relative_to(src).as_posix().startswith("recovery/boot/")
                if dep != layer and dep not in ALLOWED[layer] and not boot_api:
                    errors.append(f"{rel}: 规则 1，{layer} 不能 include {dep} 层的 {inc}")
            if targets:
                continue
            if name in hal and layer != "bsp" and not rel.startswith("recovery/boot/") and not (rel.startswith("recovery/ota/") and name in OTA_HAL_HEADERS):
                errors.append(f"{rel}: 规则 2，外设 HAL 头文件 {inc} 只能出现在 bsp/、recovery/boot/")
            if name in stack and layer not in ("ble", "main.c", "recovery"):
                errors.append(f"{rel}: 规则 2，协议栈头文件 {inc} 只能出现在 ble/、recovery/ 和 main.c")
            if name in rtos and layer not in ("app", "main.c") and rel != "recovery/ota/ota_server.c":
                errors.append(f"{rel}: 规则 3，FreeRTOS 头文件 {inc} 只能出现在 app/、main.c、recovery/ota/ota_server.c")
    return errors


def selftest(sdk=DEFAULT_SDK):
    tree = {
        "config/board_config.h": "",
        "bsp/bsp_gpio.h": "",
        "bsp/bsp_gpio.c": '#include "bsp_gpio.h"\n#include "board_config.h"\n#include "io_config.h"\n',
        "bsp/bsp_dbg.c": '#include "recovery/boot/bsp_boot.h"\n',
        "drivers/key/key.h": "",
        "ble/ble_app.h": "",
        "recovery/ota/ota_server.c": '#include "FreeRTOS.h"\n#include "ls_ble.h"\n#include "spi_flash.h"\n#include "ota_settings.h"\n',
        "app/ui/ui.h": "",
        "app/ui/ui.c": '#include "drivers/key/key.h"\n#include "ble/ble_app.h"\n#include "queue.h"\n',
        "recovery/boot/bsp_boot.h": "",
        "recovery/boot/bsp_boot.c": '#include "spi_flash.h"\n#include "reg_syscfg.h"\n#include "bsp/bsp_gpio.h"\n',
        "recovery/power_key.h": "",
        "recovery/main.c": '#include "ls_ble.h"\n#include "recovery/power_key.h"\n',
        "app/app_power.c": '#include "recovery/boot/bsp_boot.h"\n',
        "main.c": '#include "ls_ble.h"\n#include "platform.h"\n#include "task.h"\n#include "app/ui/ui.h"\n#include "recovery/power_key.h"\n',
    }
    bad = {
        "bsp/bad1.c": '#include "drivers/key/key.h"\n',      # 规则 1：下层引用上层
        "drivers/key/bad2.c": '#include "ble/ble_app.h"\n',  # 规则 1：drivers 引用 ble
        "ble/bad3.c": '#include "key.h"\n',                  # 规则 1：ble 引用 drivers（只写文件名）
        "drivers/key/bad4.c": '#include "io_config.h"\n',    # 规则 2
        "app/bad5.c": '#include "prf_bass.h"\n',             # 规则 2
        "ble/bad6.c": '#include "task.h"\n',                 # 规则 3
        "drivers/key/bad7.c": '# include <FreeRTOS.h>\n',    # 规则 3
        # 计划书没有点名、但在 SDK 的 HAL / 协议栈 / FreeRTOS 目录里的头文件
        "app/bad8.c": '#include "lsdmac.h"\n',                  # 规则 2：peripheral/api
        "app/bad9.c": '#include "reg_timer_type.h"\n',          # 规则 2：peripheral/inc
        "drivers/key/bad10.c": '#include "reg_lsgpio.h"\n',     # 规则 2：soc/arm_cm/le501x/integration
        "ble/bad11.c": '#include "spi_flash.h"\n',              # 规则 2：只有 recovery/ota 可用
        "app/bad12.c": '#include "ls_sys.h"\n',                 # 规则 2：module/ble
        "drivers/key/bad13.c": '#include "portmacro.h"\n',      # 规则 3
        "recovery/bad14.c": '#include "app/ui/ui.h"\n',        # Recovery 不依赖 APP
        "recovery/bad15.c": '#include "ble/ble_app.h"\n',      # Recovery 不依赖 APP 的 BLE
        "recovery/bad16.c": '#include "io_config.h"\n',        # HAL 仅限 Recovery 的 boot/
        "bsp/bad17.c": '#include "recovery/power_key.h"\n', # bsp 仅可引用 boot/ 接口
    }
    with tempfile.TemporaryDirectory() as d:
        for rel, text in {**tree, **bad}.items():
            p = Path(d, rel)
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text(text, encoding="utf-8")
        errors = check(d, sdk)
        hit = {e.split(":")[0] for e in errors}
        assert hit == set(bad), f"应只报 {sorted(bad)}，实际 {sorted(hit)}"
        assert len(errors) == len(bad), errors
    print("check_layers 自检通过")
    return 0


def main(argv):
    if argv[1] == "--selftest":
        return selftest(*argv[2:3])
    errors = check(*argv[1:3])
    for e in errors:
        print(e)
    print(f"check_layers：{len(errors)} 处违规")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    sys.stderr.reconfigure(encoding="utf-8")
    sys.exit(main(sys.argv))
