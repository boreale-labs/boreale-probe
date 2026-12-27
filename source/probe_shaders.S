// The display trial's two shaders, compiled by uam (Switch) or uam2 (Switch 2).
    .section .rodata
    .global probe_vsh, probe_vsh_end, probe_fsh, probe_fsh_end
    .balign 256
probe_vsh:
    .incbin "probe_vsh.dksh"
probe_vsh_end:
    .balign 256
probe_fsh:
    .incbin "probe_fsh.dksh"
probe_fsh_end:
