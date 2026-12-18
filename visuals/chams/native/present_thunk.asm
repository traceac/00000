R"chams(
db 51 52 41 50 41 51
db 48 83 EC 28
db 48 B8
imm64 state
db FF 80 A8 00 00 00
db 83 B8 B4 00 00 00 00
jne out
db C7 80 B4 00 00 00 01 00 00 00
db 83 78 04 00
je nocmd
db 48 B8
imm64 create
db FF D0
nocmd:
db 48 B8
imm64 state
db 48 83 B8 00 04 00 00 00
je nolist
db 48 B8
imm64 interp
db FF D0
nolist:
db 48 B8
imm64 state
db C7 80 B4 00 00 00 00 00 00 00
out:
db 48 83 C4 28
db 41 59 41 58 5A 59
db 49 BA
imm64 state
db 4D 8B 5A 20
db 41 FF E3
)chams"
