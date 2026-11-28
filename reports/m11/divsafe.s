.intel_syntax noprefix
.text
.globl _L1M1_5_6372617465F4_6d61696e
.type _L1M1_5_6372617465F4_6d61696e, @function
_L1M1_5_6372617465F4_6d61696e:
  push rbp
  mov rbp, rsp
  sub rsp, 112
.Lmain_b0:
  mov eax, 20
  mov dword ptr [rbp-8], eax
  mov eax, 4
  mov dword ptr [rbp-16], eax
  mov eax, 1
  mov dword ptr [rbp-56], eax
  mov eax, dword ptr [rbp-16]
  mov ecx, 0
  test eax, ecx
  sete al
  movzx eax, al
  mov byte ptr [rbp-64], al
  mov eax, dword ptr [rbp-16]
  mov ecx, dword ptr [rbp-56]
  cmove eax, ecx
  mov dword ptr [rbp-48], eax
  mov eax, 0
  mov dword ptr [rbp-104], eax
  mov eax, dword ptr [rbp-8]
  mov ecx, -2147483648
  cmp eax, ecx
  sete al
  movzx eax, al
  mov byte ptr [rbp-80], al
  mov eax, dword ptr [rbp-16]
  mov ecx, -1
  cmp eax, ecx
  sete al
  movzx eax, al
  mov byte ptr [rbp-88], al
  mov al, byte ptr [rbp-80]
  mov cl, byte ptr [rbp-88]
  and al, cl
  mov byte ptr [rbp-96], al
  mov al, byte ptr [rbp-96]
  mov cl, 0
  test al, cl
  mov eax, dword ptr [rbp-8]
  mov ecx, dword ptr [rbp-104]
  cmovne eax, ecx
  mov dword ptr [rbp-40], eax
  mov al, byte ptr [rbp-64]
  mov cl, byte ptr [rbp-96]
  or al, cl
  mov byte ptr [rbp-72], al
  cdq
  mov eax, dword ptr [rbp-40]
  mov ecx, dword ptr [rbp-48]
  idiv ecx
  mov dword ptr [rbp-24], eax
  mov al, byte ptr [rbp-72]
  mov cl, 1
  xor al, cl
  mov byte ptr [rbp-32], al
  mov al, byte ptr [rbp-32]
  test al, al
  jne .Lmain_b1
  jmp .Lmain_b2
.Lmain_b1:
  mov eax, dword ptr [rbp-24]
  leave
  ret
.Lmain_b2:
  call langc_rt_trap@PLT
  ud2
.size _L1M1_5_6372617465F4_6d61696e, .-_L1M1_5_6372617465F4_6d61696e
.section .note.GNU-stack,"",@progbits
