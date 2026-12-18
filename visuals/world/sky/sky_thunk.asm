R"sky(
; PSSetShader hook: the pixel shader of the sky pass is swapped for the storm shader
db 49 BA
imm64 state
db 41 83 3A 00
je orig
db 41 FF 42 60
db 49 83 BA 00 04 00 00 00
jne runlist
back:
db 48 85 D2
je notsky
db 4D 8B 5A 48
db 4C 39 1C 24
jne notsky
db 4C 8B 9C 24
imm32 step
db 4D 3B 5A 50
jb notsky
db 4D 3B 5A 58
jb inrange
jmp notsky
inrange:
; shader effects: one call at the start of a sky group, the opaque scene is complete and the sky is not drawn yet
db 41 83 7A 68 00
jne nofx
db 49 83 BA 90 00 00 00 00
je nofx
db 41 FF 82 9C 00 00 00
db 51
db 52
db 41 50
db 41 51
db 48 83 EC 28
db 41 FF 92 90 00 00 00
db 48 83 C4 28
db 41 59
db 41 58
db 5A
db 59
db 49 BA
imm64 state
nofx:
; our sky replaces the shader only when the host asks for it, otherwise the call goes through
db 49 83 7A 08 00
je skyoff
db 49 83 7A 10 00
je skyoff
db 41 83 BA 98 00 00 00 00
je skyoff
; sky call confirmed, kind = index of the call inside one consecutive sky group
db 41 8B 42 68
db 85 C0
jne cont
db 41 C7 42 6C 00 00 00 00
cont:
db 41 8B 42 6C
db 41 C7 42 68 01 00 00 00
db 41 FF 42 6C
db 41 FF 42 64
db 51
db 52
db 41 50
db 41 51
db 48 83 EC 38
; constant buffer image: host params, kind, view projection rows, viewport
db 41 0F 10 82 00 01 00 00
db 41 0F 11 82 A0 01 00 00
db 41 0F 10 82 10 01 00 00
db 41 0F 11 82 B0 01 00 00
db 41 0F 10 82 20 01 00 00
db 41 0F 11 82 C0 01 00 00
db 41 0F 10 82 30 01 00 00
db 41 0F 11 82 D0 01 00 00
db 41 89 82 AC 01 00 00
db 49 8B 42 40
db 48 8B 00
db 48 85 C0
je nomat
db 48 8D 80
imm32 vm
db 0F 10 00
db 0F 10 48 10
db 0F 10 50 20
db 0F 10 58 30
db 41 0F 11 82 40 01 00 00
db 41 0F 11 8A 50 01 00 00
db 41 0F 11 92 60 01 00 00
db 41 0F 11 9A 70 01 00 00
nomat:
db 41 C7 42 70 01 00 00 00
db 48 8B 4C 24 50
db 49 8D 52 70
db 4D 8D 82 80 01 00 00
db 49 8B 42 30
db FF D0
db 49 BA
imm64 state
; UpdateSubresource(ctx, cb, 0, 0, image, 0, 0)
db 48 8B 4C 24 50
db 49 8B 52 10
db 45 31 C0
db 45 31 C9
db 4D 8D 9A 40 01 00 00
db 4C 89 5C 24 20
db 48 C7 44 24 28 00 00 00 00
db 48 C7 44 24 30 00 00 00 00
db 49 8B 42 20
db FF D0
db 49 BA
imm64 state
; PSSetConstantBuffers(ctx, 13, 1, &cb)
db 48 8B 4C 24 50
db BA 0D 00 00 00
db 41 B8 01 00 00 00
db 4D 8D 4A 10
db 49 8B 42 28
db FF D0
db 49 BA
imm64 state
db 48 83 C4 38
db 41 59
db 41 58
db 5A
db 59
db 49 8B 52 08
db 41 FF 62 18
skyoff:
db 41 C7 42 68 01 00 00 00
db 41 FF 42 64
jmp orig
notsky:
; the first call after a sky group ends it: the second effect pass runs now, the sky is drawn
db 41 83 7A 68 00
je nopost
db 49 83 BA A0 00 00 00 00
je nopost
db 41 C7 42 68 00 00 00 00
db 41 FF 82 A8 00 00 00
db 51
db 52
db 41 50
db 41 51
db 48 83 EC 28
db 41 FF 92 A0 00 00 00
db 48 83 C4 28
db 41 59
db 41 58
db 5A
db 59
db 49 BA
imm64 state
jmp orig
nopost:
db 41 C7 42 68 00 00 00 00
orig:
db 41 FF 62 18
runlist:
; pending create or free list, run the interpreter and come back
db 51
db 52
db 41 50
db 41 51
db 48 83 EC 28
db 49 8B 42 38
db FF D0
db 48 83 C4 28
db 41 59
db 41 58
db 5A
db 59
db 49 BA
imm64 state
jmp back
)sky"
