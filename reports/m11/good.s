.intel_syntax noprefix
.text
.globl _L1M1_5_6372617465F4_6d61696e
.type _L1M1_5_6372617465F4_6d61696e, @function
_L1M1_5_6372617465F4_6d61696e:
  push rbp
  mov rbp, rsp
  sub rsp, 48
.Lmain_b0:
  mov eax, 2
  mov dword ptr [rbp-8], eax
  mov eax, 3
  mov dword ptr [rbp-16], eax
  mov rax, qword ptr [rbp-8]
  mov rcx, qword ptr [rbp-16]
  cmp rax, rcx
  setl al
  movzx eax, al
  mov byte ptr [rbp-24], al
  mov al, byte ptr [rbp-24]
  test al, al
  jne .Lmain_b1
  jmp .Lmain_b2
.Lmain_b1:
  mov eax, 5
  mov dword ptr [rbp-40], eax
  mov eax, dword ptr [rbp-40]
  leave
  ret
.Lmain_b2:
  mov eax, 1
  mov dword ptr [rbp-32], eax
  mov eax, dword ptr [rbp-32]
  leave
  ret
.Lmain_b3:
  call langc_rt_trap@PLT
  ud2
.size _L1M1_5_6372617465F4_6d61696e, .-_L1M1_5_6372617465F4_6d61696e
.section .note.GNU-stack,"",@progbits
