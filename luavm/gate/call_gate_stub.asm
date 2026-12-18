db 49 BA
imm64 state
db F0 49 FF 42 38
db 41 83 3A 00
jne slow
pass:
db FF 25 00 00 00 00
imm64 orig
slow:
db 49 8B 42 40
db 48 85 C0
je take
db 65 4C 8B 1C 25 48 00 00 00
db 4C 39 D8
jne pass
take:
db B8 01 00 00 00
db 45 31 DB
db F0 45 0F B1 1A
jne pass
db 48 81 EC A8 00 00 00
db 4C 89 94 24 80 00 00 00
db 48 B8
imm64 orig
db FF D0
db 48 89 84 24 88 00 00 00
db 0F 11 84 24 90 00 00 00
db 4C 8B 94 24 80 00 00 00
db 49 8B 42 08
db 49 8B 4A 10
db 49 8B 52 18
db 4D 8B 42 20
db 4D 8B 4A 28
db 4D 8B 5A 48
db 4C 89 5C 24 20
db FF D0
db 4C 8B 94 24 80 00 00 00
db 49 89 42 30
db 66 41 0F D6 42 50
db 41 C7 42 04 01 00 00 00
db 48 8B 84 24 88 00 00 00
db 0F 10 84 24 90 00 00 00
db 48 81 C4 A8 00 00 00
db C3
