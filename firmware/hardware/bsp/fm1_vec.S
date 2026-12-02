/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 * Copyright (C) 2026 Kerem Kilic (Ellic Studio): the resume after a fault of the second core's (from Melodee) */
/* 128 fatal-vector stubs, 6 bytes each: VEC[n] = fm1_fatal_stubs + 6*n.
 * The call leaves rets = stub + 6, so common code recovers n. */
	.section .text.fm1vec,"ax",@progbits
	.globl fm1_fatal_stubs
	.balign 2
fm1_fatal_stubs:
	.rept 128
	[--sp] = {rets}
	call fm1_fatal_common
	.endr

	.section .text.fm1vec_common,"ax",@progbits
	.globl fm1_fatal_common
fm1_fatal_common:
	trigger
	[--sp] = {sp, ssp, usp, icfg, psr, rets, retx, rete, reti}
	[--sp] = {r15-r0}
	r0 = sp				/* frame: r0..r15, reti, rete, retx, rets(stub+6), psr, icfg, usp, ssp, sp, rets(orig) */
#if COMPUTE_BLE
	/* Snapshot branch history before entering C or traversing the journal. */
	r1 = cnum
	r1 = r1 << 9
	r2 = 0x01eef1c4
	r1 += r2
	r4 = [r1+0]
	r5 = [r1+4]
	r6 = [r1+8]
	r7 = [r1+12]
	[--sp] = {r7-r4}
	r1 = sp
	call fm1_log_exception
	sp += 16
	r0 = sp
#endif
	call fm1_fault_c
	/* fm1_fault_c returns only after a fault of the second core's taken here (CPU1 now held: fm1_cpu1.h): resume
	 * as an ISR wrapper does. reti, the interrupted rets and psr move to the frame's last three words (f[23..25]),
	 * where {psr, rets, reti} = [sp++] reads them; that also leaves sp where the exception found it (Melodee's,
	 * keremimo; MPL-2.0 by agreement: https://github.com/hugelton/felucca-bsp/issues/5) */
	r0 = [sp+64]			/* f[16] reti */
	r1 = [sp+100]			/* f[25] the interrupted rets */
	r2 = [sp+80]			/* f[20] psr */
	[sp+92] = r0
	[sp+96] = r1
	[sp+100] = r2
	{r15-r0} = [sp++]
	sp += 28			/* f[16..22] */
	{psr, rets, reti} = [sp++]
	csync
	rti
