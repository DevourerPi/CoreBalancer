EXTERN EnsureProxyLoaded : PROC
EXTERN g_OrigFuncs : QWORD

.code

DEFINE_THUNK MACRO idx, name
PUBLIC ProxyStub_&name
ProxyStub_&name PROC
    mov rax, qword ptr [g_OrigFuncs + idx * 8]
    test rax, rax
    jnz short @F
    sub rsp, 48h
    mov qword ptr [rsp + 20h], rcx
    mov qword ptr [rsp + 28h], rdx
    mov qword ptr [rsp + 30h], r8
    mov qword ptr [rsp + 38h], r9
    call EnsureProxyLoaded
    mov r9,  qword ptr [rsp + 38h]
    mov r8,  qword ptr [rsp + 30h]
    mov rdx, qword ptr [rsp + 28h]
    mov rcx, qword ptr [rsp + 20h]
    add rsp, 48h
    mov rax, qword ptr [g_OrigFuncs + idx * 8]
@@:
    jmp rax
ProxyStub_&name ENDP
ENDM

DEFINE_THUNK 0, GetFileVersionInfoA
DEFINE_THUNK 1, GetFileVersionInfoByHandle
DEFINE_THUNK 2, GetFileVersionInfoExA
DEFINE_THUNK 3, GetFileVersionInfoExW
DEFINE_THUNK 4, GetFileVersionInfoSizeA
DEFINE_THUNK 5, GetFileVersionInfoSizeExA
DEFINE_THUNK 6, GetFileVersionInfoSizeExW
DEFINE_THUNK 7, GetFileVersionInfoSizeW
DEFINE_THUNK 8, GetFileVersionInfoW
DEFINE_THUNK 9, VerFindFileA
DEFINE_THUNK 10, VerFindFileW
DEFINE_THUNK 11, VerInstallFileA
DEFINE_THUNK 12, VerInstallFileW
DEFINE_THUNK 13, VerLanguageNameA
DEFINE_THUNK 14, VerLanguageNameW
DEFINE_THUNK 15, VerQueryValueA
DEFINE_THUNK 16, VerQueryValueW

END
