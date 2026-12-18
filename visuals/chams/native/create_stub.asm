R"chams(
db 48 83 EC 48
db 48 B8
imm64 state
db 8B 48 04
db 85 C9
je none
db 48 C7 80 90 00 00 00 00 00 00 00
db 83 F9 01
jne nvs
db 48 8B 48 10
db 48 8B 90 80 00 00 00
db 4C 8B 80 88 00 00 00
db 4D 31 C9
db 4C 8D 90 90 00 00 00
db 4C 89 54 24 20
db FF 90 20 01 00 00
jmp fin
nvs:
db 48 B8
imm64 state
db 83 F9 02
jne nps
db 48 8B 48 10
db 48 8B 90 80 00 00 00
db 4C 8B 80 88 00 00 00
db 4D 31 C9
db 4C 8D 90 90 00 00 00
db 4C 89 54 24 20
db FF 90 28 01 00 00
jmp fin
nps:
db 48 B8
imm64 state
db 83 F9 03
jne nil
db 48 8B 48 10
db 48 8D 90 10 03 00 00
db 44 8B 80 BC 00 00 00
db 4C 8B 88 80 00 00 00
db 48 8B 80 88 00 00 00
db 48 89 44 24 20
db 48 B8
imm64 state
db 4C 8D 90 90 00 00 00
db 4C 89 54 24 28
db FF 90 30 01 00 00
jmp fin
nil:
db 48 B8
imm64 state
db 83 F9 04
jne nbuf
db 48 8B 48 10
db 48 8D 90 00 02 00 00
db 4C 8B 80 98 00 00 00
db 4D 85 C0
db 74 24
db 4C 89 80 D8 03 00 00
db 48 C7 80 E0 03 00 00 00 00 00 00
db 48 C7 80 E8 03 00 00 00 00 00 00
db 4C 8D 80 D8 03 00 00
db 4C 8D 88 90 00 00 00
db FF 90 38 01 00 00
jmp fin
nbuf:
db 48 B8
imm64 state
db 83 F9 05
jne nblend
db 48 8B 48 10
db 48 8D 90 00 02 00 00
db 4C 8D 80 90 00 00 00
db FF 90 40 01 00 00
jmp fin
nblend:
db 48 B8
imm64 state
db 83 F9 06
jne nrast
db 48 8B 48 10
db 48 8D 90 00 02 00 00
db 4C 8D 80 90 00 00 00
db FF 90 48 01 00 00
jmp fin
nrast:
db 48 B8
imm64 state
db 83 F9 07
jne fin
db 48 8B 48 10
db 48 8D 90 00 02 00 00
db 4C 8D 80 90 00 00 00
db FF 90 50 01 00 00
fin:
db 48 B8
imm64 state
db C7 40 04 00 00 00 00
db FF 80 B0 00 00 00
none:
db 48 83 C4 48
db C3
)chams"
