.intel_syntax noprefix
.text
.globl _L1M1_5_6372617465F3_616464
.type _L1M1_5_6372617465F3_616464, @function
_L1M1_5_6372617465F3_616464:
  push rbp
  mov rbp, rsp
  sub rsp, 32
.Ladd_b0:
  mov dword ptr [rbp-8], edi
  mov dword ptr [rbp-16], esi
  mov eax, dword ptr [rbp-8]
  mov ecx, dword ptr [rbp-16]
  add eax, ecx
  mov dword ptr [rbp-24], eax
  mov eax, dword ptr [rbp-24]
  mov rsp, rbp
  pop rbp
  ret
.size _L1M1_5_6372617465F3_616464, .-_L1M1_5_6372617465F3_616464
.intel_syntax noprefix
.text
.globl _L1M1_5_6372617465F14_666c6f61745f6964656e74697479
.type _L1M1_5_6372617465F14_666c6f61745f6964656e74697479, @function
_L1M1_5_6372617465F14_666c6f61745f6964656e74697479:
  push rbp
  mov rbp, rsp
  sub rsp, 16
.Lfloat_identity_b0:
  movsd qword ptr [rbp-8], xmm0
  movsd xmm0, [rbp-8]
  mov rsp, rbp
  pop rbp
  ret
.size _L1M1_5_6372617465F14_666c6f61745f6964656e74697479, .-_L1M1_5_6372617465F14_666c6f61745f6964656e74697479
.intel_syntax noprefix
.text
.globl _L1M1_5_6372617465F9_737461636b5f73756d
.type _L1M1_5_6372617465F9_737461636b5f73756d, @function
_L1M1_5_6372617465F9_737461636b5f73756d:
  push rbp
  mov rbp, rsp
  sub rsp, 176
.Lstack_sum_b0:
  mov dword ptr [rbp-16], edi
  mov dword ptr [rbp-24], esi
  mov dword ptr [rbp-32], edx
  mov dword ptr [rbp-40], ecx
  mov dword ptr [rbp-48], r8d
  mov dword ptr [rbp-56], r9d
  mov rax, qword ptr [rbp+16]
  mov dword ptr [rbp-64], eax
  mov rax, qword ptr [rbp+24]
  mov dword ptr [rbp-72], eax
  mov rax, qword ptr [rbp+32]
  mov dword ptr [rbp-80], eax
  mov rax, qword ptr [rbp+40]
  mov dword ptr [rbp-88], eax
  mov eax, 0
  mov dword ptr [rbp-8], eax
  mov eax, dword ptr [rbp-8]
  mov ecx, dword ptr [rbp-16]
  add eax, ecx
  mov dword ptr [rbp-96], eax
  mov eax, dword ptr [rbp-96]
  mov ecx, dword ptr [rbp-24]
  add eax, ecx
  mov dword ptr [rbp-104], eax
  mov eax, dword ptr [rbp-104]
  mov ecx, dword ptr [rbp-32]
  add eax, ecx
  mov dword ptr [rbp-112], eax
  mov eax, dword ptr [rbp-112]
  mov ecx, dword ptr [rbp-40]
  add eax, ecx
  mov dword ptr [rbp-120], eax
  mov eax, dword ptr [rbp-120]
  mov ecx, dword ptr [rbp-48]
  add eax, ecx
  mov dword ptr [rbp-128], eax
  mov eax, dword ptr [rbp-128]
  mov ecx, dword ptr [rbp-56]
  add eax, ecx
  mov dword ptr [rbp-136], eax
  mov eax, dword ptr [rbp-136]
  mov ecx, dword ptr [rbp-64]
  add eax, ecx
  mov dword ptr [rbp-144], eax
  mov eax, dword ptr [rbp-144]
  mov ecx, dword ptr [rbp-72]
  add eax, ecx
  mov dword ptr [rbp-152], eax
  mov eax, dword ptr [rbp-152]
  mov ecx, dword ptr [rbp-80]
  add eax, ecx
  mov dword ptr [rbp-160], eax
  mov eax, dword ptr [rbp-160]
  mov ecx, dword ptr [rbp-88]
  add eax, ecx
  mov dword ptr [rbp-168], eax
  mov eax, dword ptr [rbp-168]
  mov rsp, rbp
  pop rbp
  ret
.size _L1M1_5_6372617465F9_737461636b5f73756d, .-_L1M1_5_6372617465F9_737461636b5f73756d
.intel_syntax noprefix
.text
.globl _L1M1_5_6372617465F4_6d61696e
.type _L1M1_5_6372617465F4_6d61696e, @function
_L1M1_5_6372617465F4_6d61696e:
  push rbp
  mov rbp, rsp
  sub rsp, 320
.Lmain_b0:
  mov eax, 2
  mov dword ptr [rbp-8], eax
  mov eax, 3
  mov dword ptr [rbp-16], eax
  mov eax, dword ptr [rbp-8]
  mov edi, eax
  mov eax, dword ptr [rbp-16]
  mov esi, eax
  call _L1M1_5_6372617465F3_616464@PLT
  mov dword ptr [rbp-24], eax
  mov eax, 0
  mov dword ptr [rbp-32], eax
  movabs rcx, 4602678819172646912
  movq xmm0, rcx
  movsd [rbp-40], xmm0
  mov eax, 1
  mov dword ptr [rbp-48], eax
  movabs rcx, 4607182418800017408
  movq xmm0, rcx
  movsd [rbp-56], xmm0
  mov eax, 2
  mov dword ptr [rbp-64], eax
  movabs rcx, 4609434218613702656
  movq xmm0, rcx
  movsd [rbp-72], xmm0
  mov eax, 3
  mov dword ptr [rbp-80], eax
  movabs rcx, 4611686018427387904
  movq xmm0, rcx
  movsd [rbp-88], xmm0
  mov eax, 4
  mov dword ptr [rbp-96], eax
  movabs rcx, 4613937818241073152
  movq xmm0, rcx
  movsd [rbp-104], xmm0
  mov eax, 5
  mov dword ptr [rbp-112], eax
  movabs rcx, 4616189618054758400
  movq xmm0, rcx
  movsd [rbp-120], xmm0
  mov eax, 6
  mov dword ptr [rbp-128], eax
  movabs rcx, 4618441417868443648
  movq xmm0, rcx
  movsd [rbp-136], xmm0
  mov eax, 7
  mov dword ptr [rbp-144], eax
  movabs rcx, 4620693217682128896
  movq xmm0, rcx
  movsd [rbp-152], xmm0
  mov eax, 8
  mov dword ptr [rbp-160], eax
  movabs rcx, 4622945017495814144
  movq xmm0, rcx
  movsd [rbp-168], xmm0
  sub rsp, 32
  mov eax, dword ptr [rbp-32]
  mov edi, eax
  movsd xmm0, [rbp-40]
  mov eax, dword ptr [rbp-48]
  mov esi, eax
  movsd xmm1, [rbp-56]
  mov eax, dword ptr [rbp-64]
  mov edx, eax
  movsd xmm2, [rbp-72]
  mov eax, dword ptr [rbp-80]
  mov ecx, eax
  movsd xmm3, [rbp-88]
  mov eax, dword ptr [rbp-96]
  mov r8d, eax
  movsd xmm4, [rbp-104]
  mov eax, dword ptr [rbp-112]
  mov r9d, eax
  movsd xmm5, [rbp-120]
  mov eax, dword ptr [rbp-128]
  mov qword ptr [rsp+0], rax
  movsd xmm6, [rbp-136]
  mov eax, dword ptr [rbp-144]
  mov qword ptr [rsp+8], rax
  movsd xmm7, [rbp-152]
  mov eax, dword ptr [rbp-160]
  mov qword ptr [rsp+16], rax
  movsd xmm0, [rbp-168]
  movsd qword ptr [rsp+24], xmm0
  call probe@PLT
  add rsp, 32
  mov dword ptr [rbp-176], eax
  mov eax, 0
  mov dword ptr [rbp-184], eax
  mov eax, 1
  mov dword ptr [rbp-192], eax
  mov eax, 2
  mov dword ptr [rbp-200], eax
  mov eax, 3
  mov dword ptr [rbp-208], eax
  mov eax, 4
  mov dword ptr [rbp-216], eax
  mov eax, 5
  mov dword ptr [rbp-224], eax
  mov eax, 6
  mov dword ptr [rbp-232], eax
  mov eax, 7
  mov dword ptr [rbp-240], eax
  mov eax, 8
  mov dword ptr [rbp-248], eax
  mov eax, 9
  mov dword ptr [rbp-256], eax
  sub rsp, 32
  mov eax, dword ptr [rbp-184]
  mov edi, eax
  mov eax, dword ptr [rbp-192]
  mov esi, eax
  mov eax, dword ptr [rbp-200]
  mov edx, eax
  mov eax, dword ptr [rbp-208]
  mov ecx, eax
  mov eax, dword ptr [rbp-216]
  mov r8d, eax
  mov eax, dword ptr [rbp-224]
  mov r9d, eax
  mov eax, dword ptr [rbp-232]
  mov qword ptr [rsp+0], rax
  mov eax, dword ptr [rbp-240]
  mov qword ptr [rsp+8], rax
  mov eax, dword ptr [rbp-248]
  mov qword ptr [rsp+16], rax
  mov eax, dword ptr [rbp-256]
  mov qword ptr [rsp+24], rax
  call _L1M1_5_6372617465F9_737461636b5f73756d@PLT
  add rsp, 32
  mov dword ptr [rbp-264], eax
  movabs rcx, 4614256656552045848
  movq xmm0, rcx
  movsd [rbp-272], xmm0
  movsd xmm0, [rbp-272]
  call _L1M1_5_6372617465F14_666c6f61745f6964656e74697479@PLT
  movsd qword ptr [rbp-280], xmm0
  movsd xmm0, [rbp-280]
  call float_to_int@PLT
  mov dword ptr [rbp-288], eax
  mov eax, dword ptr [rbp-24]
  mov ecx, dword ptr [rbp-176]
  add eax, ecx
  mov dword ptr [rbp-296], eax
  mov eax, dword ptr [rbp-296]
  mov ecx, dword ptr [rbp-264]
  add eax, ecx
  mov dword ptr [rbp-304], eax
  mov eax, dword ptr [rbp-304]
  mov ecx, dword ptr [rbp-288]
  add eax, ecx
  mov dword ptr [rbp-312], eax
  mov eax, dword ptr [rbp-312]
  mov rsp, rbp
  pop rbp
  ret
.size _L1M1_5_6372617465F4_6d61696e, .-_L1M1_5_6372617465F4_6d61696e
.text
.globl main
.type main,@function
main:
  sub rsp, 8
  call _L1M1_5_6372617465F4_6d61696e
  add rsp, 8
  ret
.size main, .-main
.section .note.GNU-stack,"",@progbits
