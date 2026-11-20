.section .recovery_image,"a",%progbits
.balign 256
.global suto_recovery_image
suto_recovery_image:
.incbin "build/le501x/suto_recovery.bin"
.size suto_recovery_image, . - suto_recovery_image
