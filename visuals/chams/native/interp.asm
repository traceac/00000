R"chams(
; walks the call list at [state+400h]; entry 48h bytes, header 10h bytes
db 53
db 56
db 57
db 41 54
db 48 83 EC 38
db 48 BB
imm64 state
db 48 8B B3 00 04 00 00
db 48 85 F6
je done
db 8B 3E
db 48 83 C6 10
loop:
db 85 FF
je finish
db 44 8B 66 38
db 41 F7 C4 00 00 10 00
jne guard
db 41 F7 C4 00 00 04 00
jne poke64
db 41 F7 C4 00 00 08 00
jne poke32
db 48 8B 4E 08
db 41 F6 C4 01
je a0ok
db 48 8B 09
a0ok:
db 41 F7 C4 00 00 01 00
je noskip
db 48 85 C9
je next
noskip:
db 48 8B 06
db 41 F7 C4 00 00 02 00
je direct
db 4C 8B 19
db 49 8B 04 03
direct:
db 48 8B 56 10
db 41 F6 C4 02
je a1ok
db 48 8B 12
a1ok:
db 4C 8B 46 18
db 41 F6 C4 04
je a2ok
db 4D 8B 00
a2ok:
db 4C 8B 4E 20
db 41 F6 C4 08
je a3ok
db 4D 8B 09
a3ok:
db 4C 8B 56 28
db 41 F6 C4 10
je a4ok
db 4D 8B 12
a4ok:
db 4C 89 54 24 20
db 4C 8B 56 30
db 41 F6 C4 20
je a5ok
db 4D 8B 12
a5ok:
db 4C 89 54 24 28
db 48 C7 44 24 30 00 00 00 00
db FF D0
db 48 8B 4E 40
db 48 85 C9
je next
db 48 89 01
jmp next
poke64:
db 48 8B 4E 08
db 48 8B 56 10
db 48 89 11
jmp next
poke32:
db 48 8B 4E 08
db 8B 56 10
db 89 11
jmp next
; guard: the qword at a0 must equal a1, otherwise the next a2 entries are skipped (nothing taken is left open)
guard:
db 48 8B 46 08
db 48 8B 00
db 48 3B 46 10
je next
db 8B 4E 18
db 8D 47 FF
db 39 C1
db 0F 47 C8
db 29 CF
db 6B C1 48
db 48 01 C6
next:
db 48 83 C6 48
db FF CF
jmp loop
finish:
db 48 8B 83 00 04 00 00
db 83 78 04 01
jne done
db 48 C7 83 00 04 00 00 00 00 00 00
done:
db 48 83 C4 38
db 41 5C
db 5F
db 5E
db 5B
db C3
)chams"
