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

DEFINE_THUNK 0, DirectInput8Create
DEFINE_THUNK 1, DllCanUnloadNow
DEFINE_THUNK 2, DllGetClassObject
DEFINE_THUNK 3, DllRegisterServer
DEFINE_THUNK 4, DllUnregisterServer
DEFINE_THUNK 5, GetdfDIJoystick

END
