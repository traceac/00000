R"rs(
; PreRenderJob::step, vtable slot 8: rcx = job, rdx = stats, frame time as double at stats+8
; page: +00 gen, +08 nwait, +10 dt, +18 seen[8], +58 on[8]
db 56
db 57
db 53
db 48 83 EC 20
db 48 89 CB
db 48 89 D6
db 48 B8
imm64 step
db 48 89 D9
db 48 89 F2
db FF D0
db 48 89 C7
db 49 BB
imm64 page
; no script is armed, or step left before preRender
db 49 83 7B 08 00
je done
db 85 FF
je done
; dt, then gen + 1 into r10
db F2 0F 10 46 08
db F2 41 0F 11 43 10
db 48 C7 C0 01 00 00 00
db F0 49 0F C1 03
db 48 FF C0
db 49 89 C2
; rsi = start tsc
db 0F 31
db 48 C1 E2 20
db 48 09 D0
db 48 89 C6
; hold the render thread until every armed slot has seen gen, or the budget runs out
spin:
db 49 8B 43 08
db 48 85 C0
je done
db 31 C9
db 31 D2
slot:
db 83 FA 08
je counted
db 49 83 7C D3 58 00
je next
db 4D 8B 44 D3 18
db 4D 39 D0
jne next
db FF C1
next:
db FF C2
jmp slot
counted:
db 48 39 C8
jbe done
db 0F 31
db 48 C1 E2 20
db 48 09 D0
db 48 29 F0
db 49 B8
imm64 budget
db 49 39 C0
jbe done
db F3 90
jmp spin
done:
db 89 F8
db 48 83 C4 20
db 5B
db 5F
db 5E
db C3
)rs"
