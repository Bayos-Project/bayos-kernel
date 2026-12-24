extern schedule
extern get_current_process
extern finish_switch

extern syscall_handler
extern keyboard_irq
extern lapic_eoi

global timer_int_handler

timer_int_handler:
	; store all registers on stack
	push rax
	push rbx
	push rcx
	push rdx
	push rbp
	push rsi
	push rdi
	push r8
	push r9
	push r10
	push r11
	push r12
	push r13
	push r14
	push r15

	mov rsi, 1
	jmp __do_schedule

global yield_int_handler
yield_int_handler:
	push rax
	push rbx
	push rcx
	push rdx
	push rbp
	push rsi
	push rdi
	push r8
	push r9
	push r10
	push r11
	push r12
	push r13
	push r14
	push r15

	mov rsi, 0
	; we also don't need anything here, it will fall into __do_schedule

; we need this part for the timer_int_handler and for the yield with timer_tick
; so we will do it with a shared label
__do_schedule:

	; move the stack pointer as first argument
	mov rdi, rsp
	call schedule
	; restore the old stack
	mov rsp, rax

	call finish_switch

	pop r15
	pop r14
	pop r13
	pop r12
	pop r11
	pop r10
	pop r9
	pop r8
	pop rdi
	pop rsi
	pop rbp
	pop rdx
	pop rcx
	pop rbx
	pop rax

	; return to the context we just selected
	iretq

global keyboard_int_handler
keyboard_int_handler:
	; store all registers on stack
	push rax
	push rbx
	push rcx
	push rdx
	push rbp
	push rsi
	push rdi
	push r8
	push r9
	push r10
	push r11
	push r12
	push r13
	push r14
	push r15

	call lapic_eoi

	call keyboard_irq

	; restore all registers from stack
	pop r15
	pop r14
	pop r13
	pop r12
	pop r11
	pop r10
	pop r9
	pop r8
	pop rdi
	pop rsi
	pop rbp
	pop rdx
	pop rcx
	pop rbx
	pop rax

	iretq

%define USER_SS 0x2b
%define USER_CS 0x33

global _syscall_handler
_syscall_handler:
	mov [gs:24], rsp
	mov rsp, [gs:32]

	push qword USER_SS
	push qword [gs:24]
	push r11
	push qword USER_CS
	push rcx

	push rax
	push rbx
	push rcx
	push rdx
	push rbp
	push rsi
	push rdi
	push r8
	push r9
	push r10
	push r11
	push r12
	push r13
	push r14
	push r15

	mov rdi, rsp
	sti
	call syscall_handler
	cli
	mov [rsp + 14 * 8], rax

	pop r15
	pop r14
	pop r13
	pop r12
	pop r11
	pop r10
	pop r9
	pop r8
	pop rdi
	pop rsi
	pop rbp
	pop rdx
	pop rcx
	pop rbx
	pop rax

	mov rsp, [rsp + 24]
	o64 sysret
