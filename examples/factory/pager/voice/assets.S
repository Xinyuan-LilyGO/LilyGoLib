#if defined(ARDUINO_T_VIBE_PAGER)
    .section .rodata.pager_voice,"a",@progbits
    .balign 16
    .global pager_wake_model
pager_wake_model:
    .incbin "examples/factory/pager/voice/nihaoxiaozhi.bin"
    .balign 4
    .global pager_noto16
pager_noto16:
    .incbin "examples/factory/pager/voice/noto16.bin"
#endif
