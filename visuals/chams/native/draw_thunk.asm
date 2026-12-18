R"chams(
; saves callee regs, frame D8, item/entity match, optional fill pass, optional mask pass
db 53 56 57 41 54 41 55 41 56
db 48 81 EC D8 00 00 00
db 48 89 CE
db 48 89 D3
db 4D 89 C4
db 4D 89 CD
db 49 BE
imm64 state
db 48 C7 44 24 40 00 00 00 00
db 48 C7 44 24 48 00 00 00 00
db C7 44 24 50 00 00 00 00
db 48 C7 44 24 58 00 00 00 00
db 48 C7 44 24 60 00 00 00 00
; early exits
db 49 83 7E 70 00
jne pass
db 41 83 3E 00
je pass
db 41 83 7E 08 00
je pass
db 49 83 7E 38 00
je pass
db 41 8B 4E 0C
db 85 C9
je pass
db 49 8B 96 A0 00 00 00
db 48 85 D2
je pass
; call path check, item geometry check, entity lookup
db 49 8B 86 F0 01 00 00
db 48 39 84 24 08 01 00 00
jne pass
db 49 8B 86 F8 01 00 00
db 4C 8D 94 24
imm32 wrapper_step
db 49 39 82 08 01 00 00
jne pass
db 4C 8D 94 24
imm32 item_slot
db 49 8B 82 D8 00 00 00
db 4C 8B 88
imm32 item_desc
db 49 39 99
imm32 desc_geom
jne pass
db 41 FF 46 78
db 48 8B 80
imm32 item_entity
db 45 31 C0
scan:
db 48 39 02
je hit
db 48 83 C2 38
db 41 FF C0
db 41 39 C8
jb scan
jmp pass
hit:
db 49 C7 46 70 01 00 00 00
db 41 FF 86 AC 00 00 00
db 48 89 54 24 58
db 41 F7 86 10 04 00 00 01 00 00 00
je plain
; fill pass state apply
db 49 8B 4E 18
db 48 8D 54 24 40
db 45 31 C0 45 31 C9
db 49 8B 86 D8 01 00 00
db FF D0
db 49 8B 4E 18
db 48 8D 54 24 48
db 4C 8D 44 24 50
db 49 8B 86 E0 01 00 00
db FF D0
db 49 8B 4E 18
db 48 8D 54 24 60
db 4C 8D 44 24 68
db 4C 8D 4C 24 78
db 49 8B 86 E8 01 00 00
db FF D0
db 49 8B 4E 18
db 49 8B 56 48
db 45 31 C0 45 31 C9
db 48 8B 44 24 58
db 48 83 C0 08
db 48 89 44 24 20
db 48 C7 44 24 28 00 00 00 00
db 48 C7 44 24 30 00 00 00 00
db 49 8B 86 C0 01 00 00
db FF D0
db 49 8B 4E 18
db 49 8B 56 38
db 45 31 C0 45 31 C9
db 49 8B 86 60 01 00 00
db FF D0
db 49 8B 4E 18
db BA 0D 00 00 00
db 41 B8 01 00 00 00
db 4D 8D 4E 48
db 49 8B 86 B8 01 00 00
db FF D0
db 49 8B 4E 18
db 49 8B 56 68
db 45 31 C0
db 49 8B 86 A0 01 00 00
db FF D0
db C7 84 24 80 00 00 00 00 00 80 3F
db C7 84 24 84 00 00 00 00 00 80 3F
db C7 84 24 88 00 00 00 00 00 80 3F
db C7 84 24 8C 00 00 00 00 00 80 3F
db 49 8B 4E 18
db 49 8B 56 58
db 4C 8D 84 24 80 00 00 00
db 41 B9 FF FF FF FF
db 49 8B 86 98 01 00 00
db FF D0
; hidden pixels: real depth, the farther depth state, the second color. zero means one draw
db 49 8B 86 08 04 00 00
db 48 85 C0
je vis_draw
db 48 8B 54 24 58
db 48 83 C2 08
db 49 8D 8E 60 04 00 00
db 48 8B 02
db 48 89 01
db 48 8B 42 08
db 48 89 41 08
db 48 8B 42 10
db 48 89 41 10
db 48 8B 42 18
db 48 89 41 18
db 48 8B 42 20
db 48 89 41 20
db 48 8B 42 28
db 48 89 41 28
db 49 8B 86 40 04 00 00
db 49 89 86 60 04 00 00
db 49 8B 86 48 04 00 00
db 49 89 86 68 04 00 00
db 49 8B 4E 18
db 49 8B 56 48
db 45 31 C0
db 45 31 C9
db 49 8D 86 60 04 00 00
db 48 89 44 24 20
db 48 C7 44 24 28 00 00 00 00
db 48 C7 44 24 30 00 00 00 00
db 49 8B 86 C0 01 00 00
db FF D0
db 49 8B 4E 18
db 49 8B 96 08 04 00 00
db 45 31 C0
db 49 8B 86 A0 01 00 00
db FF D0
db 48 8B 84 24 30 01 00 00
db 48 89 44 24 20
db 48 8B 84 24 38 01 00 00
db 48 89 44 24 28
db 48 8B 84 24 40 01 00 00
db 48 89 44 24 30
db 48 8B 84 24 48 01 00 00
db 48 89 44 24 38
db 48 89 F1
db 48 89 DA
db 4D 89 E0
db 4D 89 E9
db 49 8B 46 28
db FF D0
db 49 8B 4E 18
db 49 8B 56 48
db 45 31 C0
db 45 31 C9
db 48 8B 44 24 58
db 48 83 C0 08
db 48 89 44 24 20
db 48 C7 44 24 28 00 00 00 00
db 48 C7 44 24 30 00 00 00 00
db 49 8B 86 C0 01 00 00
db FF D0
db 49 8B 4E 18
db 49 8B 56 68
db 45 31 C0
db 49 8B 86 A0 01 00 00
db FF D0
vis_draw:
db 48 8B 84 24 30 01 00 00
db 48 89 44 24 20
db 48 8B 84 24 38 01 00 00
db 48 89 44 24 28
db 48 8B 84 24 40 01 00 00
db 48 89 44 24 30
db 48 8B 84 24 48 01 00 00
db 48 89 44 24 38
db 48 89 F1
db 48 89 DA
db 4D 89 E0
db 4D 89 E9
db 49 8B 46 28
db FF D0
db 48 89 C7
; fill pass state restore
db 49 8B 4E 18
db 48 8B 54 24 40
db 45 31 C0 45 31 C9
db 49 8B 86 60 01 00 00
db FF D0
db 49 8B 4E 18
db 48 8B 54 24 48
db 44 8B 44 24 50
db 49 8B 86 A0 01 00 00
db FF D0
db 49 8B 4E 18
db 48 8B 54 24 60
db 4C 8D 44 24 68
db 44 8B 4C 24 78
db 49 8B 86 98 01 00 00
db FF D0
db 48 8B 4C 24 40
db 48 85 C9
db 74 06
db 48 8B 01
db FF 50 10
db 48 8B 4C 24 48
db 48 85 C9
db 74 06
db 48 8B 01
db FF 50 10
db 48 8B 4C 24 60
db 48 85 C9
db 74 06
db 48 8B 01
db FF 50 10
jmp after
plain:
db 48 8B 84 24 30 01 00 00
db 48 89 44 24 20
db 48 8B 84 24 38 01 00 00
db 48 89 44 24 28
db 48 8B 84 24 40 01 00 00
db 48 89 44 24 30
db 48 8B 84 24 48 01 00 00
db 48 89 44 24 38
db 48 89 F1
db 48 89 DA
db 4D 89 E0
db 4D 89 E9
db 49 8B 46 28
db FF D0
db 48 89 C7
after:
; living stamps the red mask channel, a corpse (mode sign bit) stamps green, and only when its own outline is on
db 48 8B 44 24 58
db 8B 40 2C
db F7 C0 00 00 00 80
jne dead_mask
db 41 F7 86 10 04 00 00 02 00 00 00
je mk_done
jmp mask_go
dead_mask:
db 41 F7 86 10 04 00 00 04 00 00 00
je mk_done
mask_go:
db 49 8B 4E 18
db 49 8B 56 48
db 45 31 C0
db 45 31 C9
db 48 8B 44 24 58
db 48 83 C0 08
db 48 89 44 24 20
db 48 C7 44 24 28 00 00 00 00
db 48 C7 44 24 30 00 00 00 00
db 49 8B 86 C0 01 00 00
db FF D0
db 49 8B 4E 18
db BA 0D 00 00 00
db 41 B8 01 00 00 00
db 4D 8D 4E 48
db 49 8B 86 B8 01 00 00
db FF D0
db 49 83 BE 20 04 00 00 00
je mk_done
db 49 83 BE 28 04 00 00 00
je mk_done
db C7 84 24 A0 00 00 00 01 00 00 00
db 49 8B 4E 18
db 48 8D 94 24 A0 00 00 00
db 4C 8D 84 24 B0 00 00 00
db 49 8B 86 30 04 00 00
db FF D0
db 8B 84 24 B8 00 00 00
db 41 3B 86 14 04 00 00
jne mk_done
db 8B 84 24 BC 00 00 00
db 41 3B 86 18 04 00 00
jne mk_done
db 48 C7 84 24 90 00 00 00 00 00 00 00
db 48 C7 84 24 98 00 00 00 00 00 00 00
db 49 8B 4E 18
db BA 01 00 00 00
db 4C 8D 84 24 90 00 00 00
db 4C 8D 8C 24 98 00 00 00
db 49 8B 86 90 01 00 00
db FF D0
db 48 83 BC 24 90 00 00 00 00
je mk_rel
db 48 C7 84 24 A8 00 00 00 00 00 00 00
db 49 8B 4E 18
db 48 8D 94 24 A8 00 00 00
db 45 31 C0 45 31 C9
db 49 8B 86 D8 01 00 00
db FF D0
db 49 8B 4E 18
db BA 01 00 00 00
db 4D 8D 86 20 04 00 00
db 45 31 C9
db 49 8B 86 88 01 00 00
db FF D0
db 49 8B 4E 18
db 49 8B 96 28 04 00 00
db 45 31 C0 45 31 C9
db 49 8B 86 60 01 00 00
db FF D0
db 48 8B 84 24 30 01 00 00
db 48 89 44 24 20
db 48 8B 84 24 38 01 00 00
db 48 89 44 24 28
db 48 8B 84 24 40 01 00 00
db 48 89 44 24 30
db 48 8B 84 24 48 01 00 00
db 48 89 44 24 38
db 48 89 F1
db 48 89 DA
db 4D 89 E0
db 4D 89 E9
db 49 8B 46 28
db FF D0
db 41 FF 86 38 04 00 00
db 49 8B 4E 18
db 48 8B 94 24 A8 00 00 00
db 45 31 C0 45 31 C9
db 49 8B 86 60 01 00 00
db FF D0
db 49 8B 4E 18
db BA 01 00 00 00
db 4C 8D 84 24 90 00 00 00
db 4C 8B 8C 24 98 00 00 00
db 49 8B 86 88 01 00 00
db FF D0
db 48 8B 8C 24 A8 00 00 00
db 48 85 C9
db 74 06
db 48 8B 01
db FF 50 10
mk_rel:
db 48 8B 8C 24 90 00 00 00
db 48 85 C9
db 74 06
db 48 8B 01
db FF 50 10
db 48 8B 8C 24 98 00 00 00
db 48 85 C9
db 74 06
db 48 8B 01
db FF 50 10
mk_done:
db 49 C7 46 70 00 00 00 00
jmp leave
pass:
db 48 8B 84 24 30 01 00 00
db 48 89 44 24 20
db 48 8B 84 24 38 01 00 00
db 48 89 44 24 28
db 48 8B 84 24 40 01 00 00
db 48 89 44 24 30
db 48 8B 84 24 48 01 00 00
db 48 89 44 24 38
db 48 89 F1
db 48 89 DA
db 4D 89 E0
db 4D 89 E9
db 49 8B 46 28
db FF D0
db 48 89 C7
leave:
db 48 89 F8
db 48 81 C4 D8 00 00 00
db 41 5E 41 5D 41 5C 5F 5E 5B
db C3
)chams"
