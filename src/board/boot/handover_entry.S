/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The last instructions of the bootloader (S-05.008, S-05.013, S-05.014),
 * in the L2 handover reserve with the load function they hand the kernel:
 *
 *   opxy_handover_enter(config_addr in R0, sp in R1)
 *
 * moves SP into the reserve, calls the boot kernel at 0x04000008 with the
 * configuration block's address, and when it returns writes EVT2 to EVT15
 * and SP and FP from opxy_handover_os (S-05.014), turns the CPLBs and
 * caches on, reads RCU0_SVECT0 and jumps there with IMASK = 0x8800. The caller runs at IVG15 with nothing
 * else active and interrupts off, so IPEND reads 0x8000 at the OS's first
 * instruction.
 *
 * S-05.013: when the kernel returns, RCU0_SVECT0 is the entry. R0 is not a result: on
 * a unit it read 0x000900D8 after a load that had gone through, so it is not looked at.
 */

/* BP_CFG, CLRBP with the branch types' enables, and SYSCFG.BPEN: start.S's.
 * tests/unit/test_drv_start.c checks them. */
#define BPCFG_HI    0x1FC0
#define BPCFG_LO    0xA000
#define BPCLR_H     0x0277
#define BPCLR_L     0x8001
#define BPEN_BIT    8
#define BPCLR_TURNS 150		/* a cycle each at the least */

/* ICU_EVT2, ICU_ILAT and RCU0_SVECT0 (waffle/drivers/bf70x/coremmr.h, rcu.h),
 * the vectors written from EVT2 on, and the boot kernel's call address
 * (S-05.008). The same test checks them. */
#define ICU_HI      0x1FC0
#define EVT2_LO     0x2008
#define ILAT_LO     0x210C
#define OS_EVTS     14
#define SVECT0_HI   0x2000
#define SVECT0_LO   0x0020
#define KERNEL_HI   0x0400
#define KERNEL_LO   0x0008

	.section .handover.text, "ax"
	.p2align 2

	.global _opxy_handover_enter
	.type _opxy_handover_enter, STT_FUNC
_opxy_handover_enter:
	CLI R2;
	SP = R1;
	R2 = 0;
	FP = R2;
	SP += -12;			/* the callee's argument area */
	/* Anomaly 19000047: the load writes new code over L1 code this image
	 * has run, and the branch predictor keeps entries by address. Its
	 * steps, before the first such store: CSYNC, clear the tables, BPEN
	 * off, 150 cycles, BPEN on. Only ROM and reserve code runs from here
	 * to the OS. */
	CSYNC;
	P0.L = BPCFG_LO;
	P0.H = BPCFG_HI;
	R1.L = BPCLR_L;
	R1.H = BPCLR_H;
	[P0] = R1;
	R1 = SYSCFG;
	BITCLR(R1, BPEN_BIT);
	SYSCFG = R1;
	P0 = BPCLR_TURNS (Z);
.Lbpclr:
	P0 += -1;
	CC = P0 == 0;
	IF !CC JUMP .Lbpclr;
	BITSET(R1, BPEN_BIT);
	SYSCFG = R1;
	CSYNC;
	P0.L = KERNEL_LO;		/* S-05.008: the boot kernel */
	P0.H = KERNEL_HI;
	CALL (P0);			/* R0: the configuration block */
	P1.L = _opxy_handover_os;	/* S-05.014: SP, FP, EVT2 to EVT15 */
	P1.H = _opxy_handover_os;
	R1 = [P1++];
	R2 = [P1++];
	P2.L = EVT2_LO;
	P2.H = ICU_HI;
	P0 = OS_EVTS;
.Levt:
	R0 = [P1++];
	[P2++] = R0;
	P0 += -1;
	CC = P0 == 0;
	IF !CC JUMP .Levt;
	CSYNC;
#if !defined(OPXY_TEST_OS)
	/* S-05.011, S-05.014, S-05.016: the CPLBs and caches of
	 * opxy_ho_cache, then the DDR controller idle. The helper is in the
	 * reserve and touches only MMRs; it runs on the reserve stack, and
	 * clobbers R1 and R2 (SP, FP), reloaded after. */
	CALL _opxy_ho_finish;
	P1.L = _opxy_handover_os;
	P1.H = _opxy_handover_os;
	R1 = [P1];
	R2 = [P1 + 4];
#endif
	SP = R1;
	FP = R2;
	/* S-05.014, S-05.015: clear any latched IVG5-IVG14 (ICU_ILAT bits 5-14,
	 * W1C) before STI, so a source latched after the teardown's CLI or during
	 * the kernel call is not taken at EVT11 in the OS's own bytes before its
	 * first instruction. */
	P1.L = ILAT_LO;
	P1.H = ICU_HI;
	R0 = 0x7FE0 (Z);		/* IVG5 to IVG14 */
	[P1] = R0;
	CSYNC;
	P0.L = SVECT0_LO;		/* S-05.013 */
	P0.H = SVECT0_HI;
	/* Anomaly 19000058: a system MMR read at an 8-byte boundary, three NOPs
	 * after it (waffle/drivers/mmr.h); the padding is NOPs. */
	.p2align 3
	.global _opxy_ho_svect_read
_opxy_ho_svect_read:
	P0 = [P0];
	NOP;
	NOP;
	NOP;
	R1 = 0x8800 (Z);		/* S-05.014: IMASK */
	STI R1;
	JUMP (P0);
	.size _opxy_handover_enter, . - _opxy_handover_enter
