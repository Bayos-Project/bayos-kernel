extern schedule
extern get_current_process
extern timer_tick

extern syscall_handler
extern keyboard_irq

extern lapic_eoi

extern process_list_lock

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

	call lapic_eoi

	; timer_tick is now independend so it need to be called
	call timer_tick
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
	; we also don't need anything here, it will fall into __do_schedule

; we need this part for the timer_int_handler and for the yield with timer_tick
; so we will do it with a shared label
__do_schedule:

	; move the stack pointer as first argument
	mov rdi, rsp
	call schedule
	; returns a pointer to stack, store it
	mov r15, rax

	call get_current_process
	cmp rax, 0
	je __cr3_equal
	; returns a pointer to the current process
	; first member is cr3 -> pointer points to process cr3
	mov rdx, [rax]
	mov rcx, cr3
	cmp rdx, rcx
	je __cr3_equal

	mov rcx, [rax]
	mov cr3, rcx

__cr3_equal:
	; switch to the new stack
	mov rsp, r15

	; restore the registers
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

	; release the spinlock
	mov dword [process_list_lock], 0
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

global _syscall_handler
_syscall_handler:
	sti

	push rbp
	push r15
	push r14
	push r13
	push r12
	push r11
	push rcx

	push r9
	mov r9, r8
	mov r8, r10
	mov rcx, rdx
	mov rdx, rsi
	mov rsi, rdi
	mov rdi, rax

	call syscall_handler

	pop r9

	pop rcx
	pop r11
	pop r12
	pop r13
	pop r14
	pop r15
	pop rbp

	o64 sysret
