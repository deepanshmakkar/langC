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
  mov eax, dword ptr [rbp-8]
  mov ecx, dword ptr [rbp-16]
  cmp eax, ecx
  mov eax, 0
  mov ecx, 1
  cmovl eax, ecx
  mov byte ptr [rbp-24], al
  mov al, byte ptr [rbp-24]
  cmp al, 0
  jne .Lmain_b1
  jmp .Lmain_b2
.Lmain_b1:
  mov eax, 5
  mov dword ptr [rbp-40], eax
  mov eax, dword ptr [rbp-40]
  mov rsp, rbp
  pop rbp
  ret
.Lmain_b2:
  mov eax, 1
  mov dword ptr [rbp-32], eax
  mov eax, dword ptr [rbp-32]
  mov rsp, rbp
  pop rbp
  ret
.Lmain_b3:
  call langc_rt_trap@PLT
  ud2
.size _L1M1_5_6372617465F4_6d61696e, .-_L1M1_5_6372617465F4_6d61696e
.section .note.GNU-stack,"",@progbits
