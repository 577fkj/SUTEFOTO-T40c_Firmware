MEMORY
{
  RAM (rwx) : ORIGIN = 0x0000, LENGTH = 0xc000
  FLASH (rx) : ORIGIN = 0x18034000, LENGTH = 0x26000
  EMBEDDED (r) : ORIGIN = 0x1805A000, LENGTH = 0x10000
}
INCLUDE common.ld
SECTIONS { .recovery_image : { KEEP(*(.recovery_image)) } > EMBEDDED }
ASSERT(SIZEOF(.recovery_image) == 0x10000, "Recovery copy must be 64 KiB")
