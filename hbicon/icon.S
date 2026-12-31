// The icon's picture: the app's own (icon.jpg, 256 x 256).
    .section .rodata.hbicon_jpg, "a"
    .global hbicon_jpg
    .global hbicon_jpg_end
    .balign 4
hbicon_jpg:
    .incbin "icon.jpg"
hbicon_jpg_end:
