db 48 83 EC 68
db 49 BA
imm64 state
db 41 83 3A 00
je tail
db 4D 85 C0
je tail
db 4D 85 C9
je tail
db F3 41 0F 10 42 08
db F3 41 0F 5C 00
db F3 0F 11 44 24 40
db F3 41 0F 10 4A 0C
db F3 41 0F 5C 48 04
db F3 0F 11 4C 24 44
db F3 41 0F 10 52 10
db F3 41 0F 5C 50 08
db F3 0F 11 54 24 48
db 0F 28 D8
db F3 0F 59 DB
db 0F 28 E1
db F3 0F 59 E4
db F3 0F 58 DC
db 0F 28 E2
db F3 0F 59 E4
db F3 0F 58 DC
db F3 0F 51 DB
db 0F 57 ED
db 0F 2E DD
jbe tail
db F3 41 0F 10 21
db F3 0F 59 E4
db F3 41 0F 10 69 04
db F3 0F 59 ED
db F3 0F 58 E5
db F3 41 0F 10 69 08
db F3 0F 59 ED
db F3 0F 58 E5
db F3 0F 51 E4
db 0F 57 ED
db 0F 2E E5
jbe tail
db 41 8B 42 04
db A8 01
jne wallbang
dir_only:
db 0F 28 EC
db F3 0F 5E EB
db F3 0F 59 C5
db F3 0F 59 CD
db F3 0F 59 D5
db F3 41 0F 11 01
db F3 41 0F 11 49 04
db F3 41 0F 11 51 08
db 49 FF 42 18
jmp tail
wallbang:
db F3 41 0F 10 20
db F3 41 0F 5C 62 20
db F3 0F 59 E4
db F3 41 0F 10 68 04
db F3 41 0F 5C 6A 24
db F3 0F 59 ED
db F3 0F 58 E5
db F3 41 0F 10 68 08
db F3 41 0F 5C 6A 28
db F3 0F 59 ED
db F3 0F 58 E5
db B8 00 00 10 41
db 66 0F 6E E8
db 0F 2F E5
jb dir_only
db F3 0F 5E C3
db F3 0F 5E CB
db F3 0F 5E D3
db 0F 28 E0
db F3 41 0F 59 62 14
db F3 41 0F 10 6A 08
db F3 0F 5C EC
db F3 0F 11 6C 24 50
db F3 0F 58 E4
db F3 0F 11 64 24 40
db 0F 28 E1
db F3 41 0F 59 62 14
db F3 41 0F 10 6A 0C
db F3 0F 5C EC
db F3 0F 11 6C 24 54
db F3 0F 58 E4
db F3 0F 11 64 24 44
db 0F 28 E2
db F3 41 0F 59 62 14
db F3 41 0F 10 6A 10
db F3 0F 5C EC
db F3 0F 11 6C 24 58
db F3 0F 58 E4
db F3 0F 11 64 24 48
db 4C 8D 44 24 50
db 4C 8D 4C 24 40
db 49 FF 42 18
tail:
db 48 8B 84 24 90 00 00 00
db 48 89 44 24 20
db 48 B8
imm64 orig
db FF D0
db 48 83 C4 68
db C3
