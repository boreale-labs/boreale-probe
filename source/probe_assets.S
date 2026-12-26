// The pictures and the display face of the screen (assets/), linked in as bytes.
// The paths are relative to the include path given to the assembler (-Wa,-I).
    .section .rodata.probe_assets,"a"
    .macro asset name, file
    .global \name
    .global \name\()_end
    .balign 16
\name:
    .incbin "\file"
\name\()_end:
    .endm
    asset probe_asset_sky, "sky.jpg"
    asset probe_asset_trees, "trees.png"
    asset probe_asset_display_font, "sora_semibold.ttf"
    .section .note.GNU-stack,"",%progbits
