"""核对固件中的项目侧适配确实进入最终链接，且不存在 sdk_port 残留。"""
import re
import sys
from pathlib import Path

root = Path(sys.argv[1])
asm = (root / "build/le501x/suto_40c.asm").read_text(encoding="utf-8")
map_text = (root / "build/le501x/suto_40c.map").read_text(encoding="utf-8")
required = [
    "__wrap_xTaskCreateStatic",
    "__wrap_rco_freq_counting_config",
    "__wrap_rco_freq_counting_start",
    "__wrap_io_init",
]
for symbol in required:
    if not re.search(r"\bbl\s+[0-9a-f]+\s+<" + re.escape(symbol) + r">", asm):
        sys.exit(f"firmware_adaptation：没有找到对 {symbol} 的实际调用")
if "sdk_port" in map_text.lower():
    sys.exit("firmware_adaptation：链接 map 中仍有 sdk_port")
for symbol in ("__wrap_lsi_freq_update_and_hs_to_lpcycles", "__wrap_us_to_lpcycles",
               "__wrap_lpcycles_to_hus", "__wrap_get_lsi_cnt_val", "get_lsi_cnt_val"):
    if symbol not in map_text:
        sys.exit(f"firmware_adaptation：链接 map 缺少 {symbol}")
print("firmware_adaptation：BLE 栈与 LSI 校准包装已链接，sdk_port 无残留")

recovery_asm = (root / "build/le501x/suto_recovery.asm").read_text(encoding="utf-8")
for image in (asm, recovery_asm):
    reset = re.search(r"<Reset_Handler>:\n(.*?)(?=\n\n)", image, re.S)
    early = re.search(r"<SystemInit>:\n(.*?)(?=\n\n)", image, re.S)
    if not reset or "<SystemInit>" not in reset[1] or not early or "<early_power_gpio>" not in early[1]:
        sys.exit("firmware_adaptation: early power hold is missing from startup")
    if not re.search(r"\bbl\s+[0-9a-f]+\s+<__wrap_io_init>", image):
        sys.exit("firmware_adaptation: GPIO initialization wrapper is missing")
    entry = re.search(r"<enter_image>:\n(.*?)(?=\n\n)", image, re.S)
    if not entry or not re.search(
            r"\bmsr\s+MSP,\s*r0.*\bmovs\s+r2,\s*#0.*\bmsr\s+CONTROL,\s*r2"
            r".*\bisb\b.*\bcpsie\s+i.*\bbx\s+r1", entry[1], re.S | re.I):
        sys.exit("firmware_adaptation: image handoff must select the target MSP before reset entry")
print("firmware_adaptation: both image handoffs restore privileged MSP startup before enabling interrupts")
if not re.search(r"\bbl\s+[0-9a-f]+\s+<bsp_gpio_boot_key_save>", recovery_asm):
    sys.exit("firmware_adaptation: Recovery power-key handoff is missing")
if not re.search(r"\bbl\s+[0-9a-f]+\s+<key_restore_power_press>", asm):
    sys.exit("firmware_adaptation: APP startup power-key restore is missing")
for symbol in ("ota_add_service", "ota_ctrl_handle", "ota_data_write", "fw_digest_verify"):
    if re.search(r"<" + symbol + r">:", asm):
        sys.exit(f"firmware_adaptation: APP still links {symbol}")
    if not re.search(r"<" + symbol + r">:", recovery_asm):
        sys.exit(f"firmware_adaptation: Recovery is missing {symbol}")
if not re.search(r"<bsp_boot_sync_recovery>:", asm):
    sys.exit("firmware_adaptation: APP maintenance synchronizer is missing")
print("firmware_adaptation: OTA is Recovery-only; APP retains its local synchronizer")
