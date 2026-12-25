/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef WAFFLE_BOARD_BOOT_H
#define WAFFLE_BOARD_BOOT_H

/*
 * The OP-XY's boot steps: the ops of waffle/boot/flow.h for each role, built
 * from the S-xx logic, the wire_* adapters and the drivers. One image,
 * two roles (S-01.003): opxy_main() reads the strap and runs one of them.
 */

#include <stdbool.h>
#include <stdint.h>

#include "front/handoff.h"
#include "waffle/board/ops.h"
#include "waffle/board/services.h"
#include "waffle/boot/flow.h"
#include "waffle/boot/device.h"
#include "waffle/drivers/bf70x/cplb.h"
#include "waffle/flash/layout.h"
#include "waffle/flash/settings.h"
#include "waffle/emmc/emmc.h"
#include "waffle/boot/records.h"
#include "waffle/link/link.h"
#include "waffle/psoc/psoc.h"
#include "waffle/nordic/nordic.h"
#include "waffle/bridge/master.h"
#include "waffle/bridge/slave.h"

/*
 * S-05.025: the boot prompt, a property of the build: make BOOT_PROMPT=1
 * defines OPXY_BOOT_PROMPT=1; off by default and in every release, and
 * nothing at run time turns it on. With it off the prompt's code is not in
 * the image (board/ui/prompt.c compiles to nothing, the op is NULL).
 */
/*
 * A trial boot's breadcrumbs (src/board/boot/crumbs.c): BOOT_CRUMBS=1, never in
 * a release and never in the test OS. They go to the last sector of the slot
 * the selector does not name, the trial's.
 */
#if defined(OPXY_BOOT_CRUMBS_ON) && !defined(OPXY_TEST_OS)
#define OPXY_BOOT_CRUMBS 1
void opxy_crumb(unsigned n);
#define OPXY_CRUMB(n) opxy_crumb(n)
void opxy_crumb_read(uint32_t addr);
#define OPXY_CRUMB_READ(a) opxy_crumb_read(a)
#else
#define OPXY_BOOT_CRUMBS 0
#define OPXY_CRUMB(n) ((void)0)
#define OPXY_CRUMB_READ(a) ((void)0)
#endif

/*
 * Boot milestone timing (src/board/boot/timing.c, waffle/boot/timing.h):
 * BOOT_TIMING=1, never in a release. The bootloader stamps the master's
 * milestones, repeats the report in held mode and, at a hand-over, leaves it
 * at OPXY_BOOT_TIME_RECORD, between the frame buffers and the display record;
 * the test OS built with the option reads it at entry and logs it.
 */
#define OPXY_BOOT_TIME_RECORD 0x8FFFF800u
#if defined(OPXY_BOOT_TIMING_ON) && !defined(OPXY_TEST_OS)
#define OPXY_BOOT_TIMING 1
#include "waffle/boot/timing.h"
#include "waffle/drivers/bf70x/core.h"
#include "waffle/psoc/psoc.h"
extern struct boot_time opxy_boot_time;
/* A milestone stamped now, boot_time_mark() out of line: a call at each site. */
void opxy_time_mark(unsigned id);
#define OPXY_TIME(id) opxy_time_mark(id)
void opxy_timing_start(void);
/* S-07.023 steps 1-6, as s07_startup(), with the start-up's stamps. */
int opxy_timing_startup(struct s07_psoc *p, struct s07_key_status *ks);
void opxy_timing_battery(bool on);
/* The front's stamps and the waits its flags tell of. */
void opxy_timing_front(const struct fr_handoff *ho);
/* The boot link's ops with the stream's pacing counted: the bytes whose
 * deciding sample of the ready line found it high and the time waited, and
 * the line watched through a window after each byte, in place of the settle
 * time (struct boot_time_watch). The window is the settle time, or longer
 * with make BOOT_TIMING_WINDOW_US=n, which a build without timing ignores.
 * The stream's steps, its time split by where it went, and its blocks
 * (struct boot_time_split); the stream's end stamped by the second. */
void opxy_timing_stream(struct s09_boot_ops *ops);
void opxy_timing_stream_end(void);
/* The stream's read by the flash's faster read: how it came, after
 * s02_image_read(), and what its CRC then made of it, after
 * s02_image_check(). */
void opxy_timing_slot_read(const struct s02_image *im);
void opxy_timing_slot_check(const struct s02_image *im);
/* The running slot the front's record gave; with BOOT_TIMING_INFER=1 also
 * the inference from the slots' streams run once for comparison: its
 * cycles and its answer (2: none). */
void opxy_timing_slot_given(unsigned given);
void opxy_timing_slot_inferred(unsigned given, uint64_t cycles, unsigned inferred);
#ifndef OPXY_BOOT_TIMING_WINDOW_US
#define OPXY_BOOT_TIMING_WINDOW_US OPXY_BOOT_LINK_SETTLE_US
#endif
/* The OS image's copy: armed for its eMMC reads, each read counted, the
 * link it went on and its CRC's end. */
void opxy_timing_copy(struct opxy_master *m, bool on);
void opxy_timing_read(uint32_t bytes);
/* The copy read again in single I/O (S-09.081). */
void opxy_timing_reread(void);
/* The record an OS finds after the hand-over. */
void opxy_timing_leave(void);
/* A developer hand-over's line window that no wait on PA6 came before:
 * PA6 at its start (start true), then at each sample; its first low is
 * the slave's server stop, the first high after it the slave's OS. */
void opxy_timing_pa6(bool start, bool high);
/* The slave's beacons on PC5 while the master waits for its OS: PC5 read
 * (start true: its level taken, the count afresh); each fall is the slave's
 * next step (board/boot/handover.c's ho_beacon()). */
void opxy_timing_pc5(bool start);
/* Each pass of held mode: the report, a line every 100 ms, then 2 s apart.
 * The slave's mount figures are read over the bridge before the first. */
void opxy_timing_held(struct opxy_master *m);
/* Held mode's start: the line under the logo sent (drawn or not), the
 * mount's reply with its result and error, the Nordic greeting's outcome
 * and tries; the first menu frame sent, and seen ended (a display update
 * in place of wb_display_update()). */
void opxy_timing_line(bool drawn);
void opxy_timing_mount(int32_t rc, uint32_t err);
void opxy_timing_greeting(bool answered, unsigned tries);
struct wb_display;
int opxy_timing_display_update(struct wb_display *d);
/* The slave's side of the mount: its handling of the request (start true,
 * then false) and, in it, each chunk read (start true, then false with its
 * outcome and its sectors: fewer than a chunk's are its tags alone); the eMMC driver's phases go to wb_msi_phase(). */
void opxy_timing_mount_slave(bool start);
void opxy_timing_chunk(bool start, bool ok, uint32_t sectors);
/* The slave's mount, how it went (S-12.061): the restore, the stale check
 * and a scan after a doubt; the scan before a write (S-12.062), kept apart
 * for the master's read; the master's side of that scan (start true, then
 * false), logged with the slave's figures. */
struct wire_yaffs_report;
void opxy_timing_mount_files(const struct wire_yaffs_report *r);
void opxy_timing_write_scan_slave(const struct wire_yaffs_report *r);
void opxy_timing_write_scan(struct opxy_master *m, bool start);
#define OPXY_TIMING_WRITE_SCAN(m, start) opxy_timing_write_scan(m, start)
#define OPXY_STARTUP opxy_timing_startup
#define OPXY_TIMING_START() opxy_timing_start()
#define OPXY_TIMING_BATTERY(on) opxy_timing_battery(on)
#define OPXY_TIMING_FRONT(m) opxy_timing_front(&(m)->ho)
#define OPXY_TIMING_STREAM(ops) opxy_timing_stream(ops)
#define OPXY_TIMING_STREAM_END() opxy_timing_stream_end()
#define OPXY_TIMING_SLOT_READ(im) opxy_timing_slot_read(im)
#define OPXY_TIMING_SLOT_CHECK(im) opxy_timing_slot_check(im)
#define OPXY_TIMING_COPY(m, on) opxy_timing_copy(m, on)
#define OPXY_TIMING_READ(n) opxy_timing_read(n)
#define OPXY_TIMING_REREAD() opxy_timing_reread()
#define OPXY_TIMING_LEAVE() opxy_timing_leave()
#define OPXY_TIMING_HELD(m) opxy_timing_held(m)
#define OPXY_TIMING_PC5(start) opxy_timing_pc5(start)
#define OPXY_TIMING_LOGO_KEPT(kept) \
	((kept) ? (void)(opxy_boot_time.flags |= BOOT_TIME_LOGO_KEPT) : (void)0)
#define OPXY_TIMING_LINE(drawn) opxy_timing_line(drawn)
#define OPXY_TIMING_MOUNT(rc, err) opxy_timing_mount(rc, err)
#define OPXY_TIMING_GREETING(answered, tries) opxy_timing_greeting(answered, tries)
#define OPXY_DISPLAY_UPDATE(d) opxy_timing_display_update(d)
#define OPXY_TIMING_MOUNT_SLAVE(start) opxy_timing_mount_slave(start)
#define OPXY_TIMING_CHUNK(start, ok, sectors) opxy_timing_chunk(start, ok, sectors)
#else
#define OPXY_BOOT_TIMING 0
#define OPXY_TIME(id) ((void)0)
#define OPXY_STARTUP s07_startup
#define OPXY_TIMING_START() ((void)0)
#define OPXY_TIMING_BATTERY(on) ((void)0)
#define OPXY_TIMING_FRONT(m) ((void)(m))
#define OPXY_TIMING_STREAM(ops) ((void)0)
#define OPXY_TIMING_STREAM_END() ((void)0)
#define OPXY_TIMING_SLOT_READ(im) ((void)0)
#define OPXY_TIMING_SLOT_CHECK(im) ((void)0)
#define OPXY_TIMING_COPY(m, on) ((void)0)
#define OPXY_TIMING_READ(n) ((void)0)
#define OPXY_TIMING_REREAD() ((void)0)
#define OPXY_TIMING_LEAVE() ((void)0)
#define OPXY_TIMING_HELD(m) ((void)0)
#define OPXY_TIMING_PC5(start) ((void)0)
#define OPXY_TIMING_LOGO_KEPT(kept) ((void)(kept))
#define OPXY_TIMING_LINE(drawn) ((void)(drawn))
#define OPXY_TIMING_MOUNT(rc, err) ((void)(rc))
#define OPXY_TIMING_GREETING(answered, tries) ((void)(answered))
#define OPXY_DISPLAY_UPDATE(d) wb_display_update(d)
#define OPXY_TIMING_MOUNT_SLAVE(start) ((void)0)
#define OPXY_TIMING_CHUNK(start, ok, sectors) ((void)0)
#define OPXY_TIMING_WRITE_SCAN(m, start) ((void)(m))
#endif
#if defined(OPXY_BOOT_TIMING_ON) && defined(OPXY_TEST_OS)
/* The test OS: the loading bootloader's record, taken at entry, then logged. */
void opxy_testos_timing_capture(void);
void opxy_testos_timing_log(struct opxy_master *m);
#define OPXY_TESTOS_TIMING(x) x
#else
#define OPXY_TESTOS_TIMING(x)
#endif

#ifndef OPXY_BOOT_PROMPT
#define OPXY_BOOT_PROMPT 0
#endif

/*
 * The slave's stream (S-09.002), as board/boot/master.c's slave start takes it:
 * what the running slot is compared with and read by, then the two steps.
 * opxy_stream_slot() gives the running slot, or with *established false
 * the selected one and a log line, its stream read once into the stream
 * buffer when it can be. opxy_stream_checked() gives the stream of the slot
 * to send, read now if the buffer holds another's, and whether it is to be
 * sent: S-02.016 good over those bytes, or tried (the trial mark) when
 * `running` says this start runs that slot; *len is 0 when it is not. Not in
 * the test OS, which streams nothing.
 */
struct opxy_stream_src {
	const struct s02_mem_ops *mem;	/* the memory this image was loaded into */
	struct s02_probe probe;		/* the bootloader version's bytes there */
	s02_read_fn fast;		/* the stream's faster read, or NULL */
	void *fast_ctx;
};

unsigned opxy_stream_slot(struct opxy_master *m, const struct opxy_stream_src *src,
			  bool *established);
bool opxy_stream_checked(struct opxy_master *m, unsigned slot, bool running,
			 const uint8_t **stream, uint32_t *len);
/* Whether the last slot opxy_stream_checked() judged was slot, read under
 * the trial mark (S-02.016): this start runs a tried slot. */
bool opxy_stream_trial(unsigned slot);
/* Whether that slot's image passed S-02.016, with the record it was judged
 * by in *rec; false when the last slot judged was another. */
bool opxy_stream_good(unsigned slot, struct s02_record *rec);

/*
 * With BOOT_LINK_FC=1 or 2 (S-09.009): how this start's stream went, kept
 * from the slave start for its log line and a developer's request
 * (src/board/boot/stream.c). begin() before the stream, end() with
 * s09_boot_slave()'s outcome, linked() once the bridge's start-up has ended
 * either way, which logs the line. report() writes OPXY_STREAM_REPORT bytes,
 * little-endian:
 *   +0  version (2)
 *   +1  the way: 0 byte by byte, 1 by the controller fed by the core, 2 fed by DMA
 *   +2  s09_boot_slave()'s outcome (S09_BOOT_*), +3 how it ended (S09_END_*)
 *   +4  the fall-back's cause (S09_PART_*, 0 none), +5 1 when the bridge linked,
 *   +6  1 when the slave held the line for T_STREAM, +7 1 when the stream ran
 *   +8  stream sessions, +12 parts by the controller, +16 bytes it clocked,
 *   +20 bytes sent one at a time after a fall-back, +24 the fall-back's session,
 *   +28 the slot's bytes before it, +32 the stream's time in us (from the wait
 *   for the ready line), +36 the guards' time, +40 the waits for the line,
 *   +44 the longest such wait, +48 parts begun with the line high, +52 the
 *   guard's length, +56 the driver's four fault words of the part that fell back,
 *   +72 SPI0_STAT reads in the parts' waits, +76 those with FCS set, +80 the
 *   parts that saw it, +84 the slot's bytes before the first such part, plus
 *   one (0 none) (struct opxy_boot_fcs). Version 1 ended at +72.
 * The macros sit on the slave start's own lines and are empty in every other build.
 */
/*
 * S-09.019, with BOOT_LINK_FC=1 or 2 or BOOT_L1_CHECK=1 (OPXY_BOOT_L1_CHECK):
 * the slave checks its L1 code, which the
 * front's check of the loaded image does not read (S-01.023), before it
 * serves the bridge or touches the eMMC, against the mark tools/mkldr.py
 * fills (mark_l1()): the address and length of the run the stream loads into
 * L1 code and the CRC-32 of its bytes. opxy_l1_check() takes the mark and a
 * reader of one word; opxy_l1_code_ok() reads L1 code with L1DM_DCTL.ENX set
 * (target only). A mark left as compiled fails.
 */
struct opxy_l1_mark {
	uint32_t magic, addr, len, crc;
};
#define OPXY_L1_MARK_EMPTY 0x4C314D30u	/* as compiled */
#define OPXY_L1_MARK_FULL  0x4C314D31u	/* as mkldr.py fills it */
#if OPXY_BOOT_L1_CHECK && !defined(OPXY_TEST_OS)
extern const volatile struct opxy_l1_mark opxy_l1_mark;
bool opxy_l1_check(const volatile struct opxy_l1_mark *mk, uint32_t (*word)(uint32_t addr));
bool opxy_l1_code_ok(void);
#endif

#define OPXY_STREAM_REPORT 88u
#if OPXY_BOOT_LINK_FC && !defined(OPXY_TEST_OS)
void opxy_stream_begin(void);
void opxy_stream_end(int rc, int end);
void opxy_stream_linked(struct opxy_master *m);
size_t opxy_stream_report(uint8_t *out);
#define OPXY_STREAM_BEGIN() opxy_stream_begin()
#define OPXY_STREAM_END(rc, end) opxy_stream_end((rc), (end))
#define OPXY_STREAM_LINKED(m) opxy_stream_linked(m)
#else
#define OPXY_STREAM_BEGIN() ((void)0)
#define OPXY_STREAM_END(rc, end) ((void)0)
#define OPXY_STREAM_LINKED(m) ((void)0)
#endif

/* The UART software buffers (S-06's links; S-13b.070, .071). */
#define OPXY_UART_BUF 0x800u
/* S-13b.070: the PSoC link's DMA receive ring, 40.96 ms of the line. */
#define OPXY_PSOC_RING 0x1000u

/* S-05.004: the longest wait for the PSoC link's queued bytes to leave; a
 * full ring takes 20.5 ms at 1 Mbaud (S-13b.071). */
#define OPXY_PSOC_DRAIN_US 25000u

/* S-03 transfers: 16 MSI descriptors of 4 KiB move 128 sectors. */
#define OPXY_MSI_DESC 16u
/* S-13b.057: the whole bring-up is made at most this many times. */
#define OPXY_EMMC_TRIES 2u
/* S-09.018: a repeat starts only this soon after the first try began. */
#define OPXY_EMMC_REPEAT_US 1500000u

struct opxy_emmc_more;

/* Where an eMMC request of the store stopped (struct opxy_emmc_note). */
enum opxy_note_why {
	OPXY_NOTE_DRIVER = 0,	/* in the driver: its fault record says where */
	OPXY_NOTE_DOWN,		/* the eMMC down, or S-03.009's switches failed */
	OPXY_NOTE_UNKNOWN,	/* no partition known since a failed select (S-03.063) */
	OPXY_NOTE_REFUSED,	/* refused by the store (S-03.002, S-03.075, an argument) */
	OPXY_NOTE_COUNT
};

/* The note's pc_flags. */
#define OPXY_NOTE_PC_BEFORE 0x01u	/* pc_before holds a value */
#define OPXY_NOTE_PC_AFTER  0x02u	/* pc_after holds a value */

/*
 * The first failing boot-partition select, or the first failing sector
 * read, since the storage started: for the test OS's report. EXT_CSD[179]
 * before is the value the select started from (kept, or read by its CMD8);
 * after is what the next CMD8 read. Plain words, so another CPU can peek it.
 */
struct opxy_emmc_note {
	uint8_t seen;		/* 1: recorded */
	uint8_t part;		/* the partition asked for (select) or selected (read) */
	uint8_t why;		/* enum opxy_note_why */
	uint8_t pc_flags;
	uint8_t pc_before;
	uint8_t pc_after;
	uint8_t pad[2];
	uint32_t sector;	/* a read's first sector */
	uint32_t count;		/* a read's sector count */
	struct wb_msi_fault f;	/* the driver's first fault in the request */
};

/*
 * The eMMC and the yaffs2 volume on the CPU whose MSI0 drives them: the
 * OP-XY's slave (S-13b.050), or the OP-1F's main CPU (S-13b.060), which
 * serves the same s09_store_ops to its own bridge client
 * (s09_master_local()). Device-dependent: the bus width (S-13b.061), the
 * select (S-03.012 in place of S-03.005), the shutdown (S-03.013 in place
 * of S-03.011), the sector count accepted (S-03.001) and the user area's
 * footprint (S-03.075). One per CPU (src/board/storage/storage.c).
 */
struct opxy_storage {
	struct opxy_hw *hw;
	const struct wb_device *dev;
	const struct wb_msi_config *msi, *msi_bringup;
	_Alignas(32) uint8_t ext_csd[512];	/* the eMMC driver's DMA (S-13b.054) */
	/* S-13b.059: false after a failed bring-up; then emmc_ops fail at
	 * once, and nothing of ext_csd is used. */
	bool emmc_up;
	/* S-03.002: up, but not the eMMC of S-03.001: its user area is never
	 * read or written, nor a boot partition written. */
	bool emmc_other;
	bool features;		/* S-03.009's switches made */
	/* S-03.011, S-03.013: the power-off notification given; no command
	 * until a request needs the eMMC, which first brings it up again. */
	bool emmc_notified;
	/* The partition the eMMC has selected (S-03.007): 0, 1 or 2, or
	 * OPXY_PART_UNKNOWN after a select that failed. */
	unsigned part;
	struct s03_emmc_ops emmc_ops;
	/* The erase with an argument and the reliable write, on emmc_ops'
	 * ctx (waffle/board/emmc_bridge.h); NULL while the eMMC is down. */
	const struct opxy_emmc_more *emmc_more;
	struct s03_env emmc;
	/* S-03.012: the select byte as the eMMC holds it (the OP-1F) */
	struct s03_select_keep sel;
	struct s09_store_ops store;
	/* the report's records of a failure (struct opxy_emmc_note) */
	struct opxy_emmc_note note_select, note_read;
	bool pc_after_pending;	/* note_select waits for the next CMD8 */
	bool pc_read;		/* this request's CMD8 read pc_value */
	uint8_t pc_value;
#if defined(OPXY_TEST_OS)
	/* The test OS's bring-up steps (waffle/testos.h); NULL: none kept. */
	int (*note)(void *ctx, unsigned step, int rc);
	void *note_ctx;
#endif
};

#if !defined(__bfin__)
/* The host's unit tests stand in for the DMA: the store's bounce buffer. */
uint8_t *opxy_storage_bounce(void);
#endif

struct opxy_master {
	struct opxy_hw hw;
	struct s06_clock clock;
	/* S-18: the device, from the front's record (S-18.005) or decided at
	 * entry without one (S-18.002 to S-18.004), and how (enum
	 * wb_dev_how); NULL reads as the OP-XY (opxy_dev()). With
	 * WB_DEV_UNKNOWN, the first stage's n and c (S-18.004). */
	const struct wb_device *dev;
	uint8_t dev_how;
	uint32_t fs_n, fs_c;
	/* S-18.002: an OP-XY main CPU whose strap read PA2 = 0; a main CPU
	 * whose boot mode was not 1 (the fallback sample, flags bit 12) */
	bool role_disagrees;
	bool role_fallback;
	/* S-13b.060: the main CPU's own eMMC and volume (emmc-on-main),
	 * served to the bridge client (s09_master_local()) */
	struct opxy_storage st;
	/* The frozen front's hand-off (front/handoff.h): front is true when
	 * the record was found whole, and ho is its copy. */
	bool front;
	struct fr_handoff ho;
	bool log_finished;		/* S-02.095: the finished mark made or tried */
	bool log_tidied;		/* and the log's erase decided */
	bool log_viewed;		/* and the log read for Device Info */
	uint32_t dma9_xmod, dma9_ymod;	/* S-01.006, kept at entry */
	uint16_t strap;			/* S-13b.001 */
	uint16_t boot_reason;		/* S-04.004: the reason this boot took */
	bool debug_key;			/* S-07.032's debug at start (S-10a) */
	/* S-13c.019: 0x51 {3C 80 02} sent after DISPON */
	bool display_lit;
	/* S-01.002: the running slot as the boot established it, kept by
	 * the slave's start for the status bar and the prompt's Running
	 * value (S-15.180). */
	bool running_established;
	uint8_t running_slot;
	/* S-02.095: the running slot is established and holds the trial mark,
	 * and whether the boot menu's mark was made or tried, and made and
	 * read back */
	bool running_trial;
	bool trial_marked;
	bool trial_reached;
	/* S-02.095, S-15.175: the boot menu opened for the trial start alone,
	 * which goes on to the OS once its mark is made (opxy_trial_continue());
	 * the time the trial's line is shown until */
	bool trial_go;
	uint64_t trial_until;
	/* S-02.097: the running slot, its record and its image's check as the
	 * slave's start found them: which settings sector is used */
	struct s02_store_slot store_slot;
	/* S-02 */
	struct s02_flash_ops flash_ops;
	struct s02_env flash;
	struct s04_meta meta;
	uint8_t meta_raw[S04_META_SIZE];
	bool meta_failed;		/* the record could not be read */
	bool meta_restore_failed;	/* S-02.065 failed: no metadata write */
	/* S-11.068 item 5: the selector this power-on's own bootloader step
	 * wrote, until the next reset. A bootloader write that may have
	 * reached the selector and did not end well forgets it; nothing else
	 * in this image writes the selector. */
	bool own_selector_set;
	struct s02_selector own_selector;
	/* S-09: the boot link, then the bridge, and the eMMC behind it */
	struct s09_boot_ops boot_ops;
	struct s09_bus_ops bus_ops;
	struct s09_master bridge;
	bool slave_present;
	/* S-05.045: a RAM start's image, a host's, while opxy_ram_start()
	 * runs: stage() copies it, the release names it */
	const uint8_t *ram_img;
	uint32_t ram_len;
	/* S-09.075: the highest rung opxy_bridge_fast() raises the link to,
	 * OPXY_LINK_CEILING from the bridge's start */
	uint8_t link_ceiling;
	struct s09_clock_msg clock_msg;	/* S-09.046: the last 0xBD sent */
	struct s03_emmc_ops emmc_ops;
	struct s03_env emmc;
	/* S-06 links: the PSoC, the Nordic, the slave (the tunnel); USB's
	 * CDC and MIDI join in held mode (opxy_usb_port). */
	struct s06_node node;
	struct s06_link link[S06_MAX_LINKS];
	struct s07_ops psoc_ops;
	struct s07_psoc psoc;
	uint32_t psoc_rx_logged;	/* the receiver's losses already logged */
	struct s08_ops nordic_ops;
	struct s08_nordic nordic;
	/* S-14, S-15, S-04's reboots, S-10c, S-17 (board/ui/services.c) */
	struct opxy_services sv;
	/* S-07.032: the one key-status reply psoc_start() read or was given;
	 * the install's selection (S-15.116) asks whether it was read */
	struct s07_key_status key_status;
	/* S-05 */
	struct s05_master_ops handoff;
	struct boot_master_ops ops;
};

/* The frozen front's own version, as its recovery HELLO gives it; outside
 * the front's boundary, so tests/unit/test_board_devhost.c holds it equal. */
#define OPXY_FRONT_VERSION 26u

/*
 * The front's hand-off record (front/handoff.h) at FR_HANDOFF_ADDR, whole:
 * its magic, version, size and CRC, copied out; the magic in L2 is then
 * cleared, so a later run never takes it again. False on the host, and when
 * there is none (the test OS).
 */
bool opxy_front_take(struct fr_handoff *out);
/*
 * S-01.023, S-18.005: the checks on the record's bytes at rec (FR_HO_SIZE
 * readable): its magic, version 3 of FR_HO_SIZE bytes, and its CRC. True
 * with the record in *out.
 */
bool opxy_front_accept(const uint8_t *rec, struct fr_handoff *out);
/* S-18.005: the device the front decided and how, from an accepted record;
 * false when either code names none, or for a device other than the OP-XY
 * on a CPU that is not the master or decided as the second CPU. */
bool opxy_front_device(const struct fr_handoff *ho, enum wb_dev_id *id, enum wb_dev_how *how);
/*
 * S-18.001 to S-18.005, the main image's side: the device and the role.
 * With a record whose device codes name one (opxy_front_device()), its
 * device, how and role (offset 14), and nothing is read. With a record
 * whose codes name none, its role, and the device decided as below, its
 * master as a main CPU whatever the boot mode. Otherwise as the
 * front decides (wb_device_decide_role()): boot mode 1 is a main CPU;
 * another boot mode takes S-18.002's fallback sample through pa2 (PA2's
 * INEN alone), PA2 = 0 the second CPU, PA2 = 1 a main CPU. A main CPU
 * reads the first stage through read (S-18.003, S-18.004; no write), up to
 * three tries. n and c are the fingerprint read, 0 when none was.
 * S-13b.001's strap sample is the caller's, after this.
 */
struct opxy_device_pick {
	const struct wb_device *dev;
	enum wb_dev_how how;
	bool master;
	bool fallback;		/* S-18.002: the role from the fallback sample */
	bool decided;		/* here, not by the record */
	uint32_t n, c;
};
void opxy_device_pick(const struct fr_handoff *ho, unsigned boot_mode,
		      wb_strap_fn pa2, void *pa2_ctx, wb_flash_read_fn read, void *ctx,
		      struct opxy_device_pick *out);
/* S-01.023: a record with FR_HO_RUNNING names the running slot,
 * established (S-01.002); false otherwise. */
bool opxy_front_running(const struct fr_handoff *ho, unsigned *slot);
/* The same, with FR_HO_TRIAL_MARKED clear: the front marked no trial
 * (S-02.101 guard 4). */
bool opxy_front_no_trial(const struct fr_handoff *ho, unsigned *slot);
/*
 * S-02.095: the main image's half of the start log. opxy_log_finish_at()
 * gives the byte and value that clear the finished bit of the entry the
 * record names, false when it names none (no flag, a slot past 1, an entry
 * past the log). opxy_start_finished() programs that byte once per boot,
 * through the master's flash accessor (S-02.040), once the boot is alive:
 * held mode's first pass, the battery wait's loop, the boot prompt shown,
 * or the OS image staged and checked. Nothing without the front's record.
 */
bool opxy_log_finish_at(const struct fr_handoff *ho, uint32_t *off, uint8_t *value);
void opxy_start_finished(struct opxy_master *m);
/*
 * S-02.095: a trial start that reaches the boot menu says so in the tried
 * slot's log. Once, at held mode's first service pass, when the running slot
 * is established and read under the trial mark, the selector names the other
 * slot, and byte 0 of the running slot's last sector reads 0xFC (the front's
 * trial start mark) with nothing else written in that sector: one 1-byte
 * program, 0xFC to OPXY_TRIAL_REACHED_BYTE, entry 1 finished. The installer
 * keeps a trial only with this mark. A failed program is not repeated.
 */
#define OPXY_TRIAL_STARTED_BYTE 0xFCu
#define OPXY_TRIAL_REACHED_BYTE 0xF0u
bool opxy_trial_reached_at(const struct s02_env *env, unsigned running, uint32_t *off);
/* The mark, once; trial_reached when its program passed and the byte reads
 * OPXY_TRIAL_REACHED_BYTE again. */
void opxy_trial_reached(struct opxy_master *m);
/*
 * S-02.095, S-15.175: a trial start whose boot menu opened for the trial
 * alone (trial_go: not by the setting, a key or a failed load) goes on to
 * the OS once its mark is made and read back: from held mode's first pass,
 * the screen it shows with s15_trial_ok_line for OPXY_TRIAL_SHOW_MS, no key
 * acting, then Continue to OS's restart (S-15.190). The selector names the
 * other slot in a trial start (opxy_trial_reached_at()), so the start after
 * that restart runs the other slot, which starts the OS. Without the mark,
 * or with the menu busy, the boot menu stays as it is. Called on every
 * pass; nothing in the test OS.
 */
#define OPXY_TRIAL_SHOW_MS 2000u
void opxy_trial_continue(struct opxy_master *m);
/*
 * S-02.101: the main image's erase of the start log, so that the front's
 * count never stops for a full log and a sector takes a bounded number of
 * one-bit programs between erases. Once per boot, after the finished mark,
 * on a normal start of the established running slot when it is the
 * selected slot: the selected slot's log is erased when it holds
 * OPXY_LOG_ERASE_USED or more used entries with this start's, named by
 * the front, the newest and finished; or when it reads full or odd.
 * Everything is read again first, as the front reads it; any doubt or
 * failed read leaves the sector alone. The erase is read back; a failure is
 * logged and stops nothing.
 */
#define OPXY_LOG_ERASE_USED 256u	/* 512 one-bit programs between erases */
/* An entry's two bits, the started bit low (S-02.095). */
#define OPXY_LOG_E_FREE       3u
#define OPXY_LOG_E_UNFINISHED 2u
#define OPXY_LOG_E_INVALID    1u

enum opxy_log { OPXY_LOG_IO, OPXY_LOG_OK, OPXY_LOG_FULL, OPXY_LOG_ODD, OPXY_LOG_NONE };

/* A slot's log as read: the front's states, with the entries used and the
 * unfinished ones just before the first free one (OPXY_LOG_OK only), and
 * whether byte 0 holds a trial's entry (0xFD, 0xFC, 0xF0, 0xF9) with every
 * other byte 0xFF. -1 when a read failed. Reads the record and the sector,
 * through env's scratch. */
struct opxy_log_scan {
	uint8_t state;		/* enum opxy_log */
	uint8_t byte0;
	bool trial_alone;
	uint16_t used;
	uint16_t unfinished;
};
int opxy_log_scan(const struct s02_env *env, unsigned slot, struct opxy_log_scan *out);

/* What the guard knows of this start. */
struct opxy_log_start {
	bool front;		/* the hand-off record was taken */
	bool logged;		/* it names this start's entry */
	uint8_t log_slot;
	uint16_t log_entry;
	bool established;	/* the running slot (S-01.002) */
	uint8_t running;
	bool trial;		/* its stream was read under the trial mark */
	/* S-02.101 guard 4: the front's version 2 record says it established
	 * no_trial_slot as the running slot and marked no trial */
	bool no_trial;
	uint8_t no_trial_slot;
};
enum opxy_log_erase { OPXY_ERASE_NO, OPXY_ERASE_USED, OPXY_ERASE_FULL, OPXY_ERASE_ODD };
/* The guard: why the sector *off, the selected slot's last sector, is to be
 * erased now, or OPXY_ERASE_NO. */
enum opxy_log_erase opxy_log_erase_at(const struct s02_env *env, const struct opxy_log_start *st,
				      uint32_t *off);
void opxy_start_log_tidy(struct opxy_master *m);
/* The selected slot's log, for Device Info: once, in held mode. */
void opxy_start_log_view(struct opxy_master *m);
/* The same again, each time Device Info's second page opens (S-15.082). */
void opxy_start_log_reread(struct opxy_master *m);
/* The INIT stage's stamps, from the hand-off (BOOT_TIMING=1 reports them). */
extern uint64_t opxy_init_cycles[3];

struct opxy_slave {
	struct opxy_hw hw;
	struct s06_clock clock;
	struct opxy_storage st;		/* the slave's eMMC and volume */
	struct s09_slave server;
	uint8_t last_cmd;		/* the last request header's command */
	enum s05_fail staged;		/* S-05.020 step 1's outcome */
	uint32_t staged_len;
	struct s06_node node;
	struct s06_link cpu_link;
	struct s09_cpu_ops cpu_ops;
	struct s05_slave_ops handoff;
	struct boot_slave_ops ops;
};

#define OPXY_PART_UNKNOWN 0xFFu

extern struct opxy_master opxy_master;
extern struct opxy_slave opxy_slave;

/* The master's device (S-18): the OP-XY until one is set. */
static inline const struct wb_device *opxy_dev(const struct opxy_master *m)
{
	return m->dev != NULL ? m->dev : &wb_device_opxy;
}

/* S-18.004: a device the front did not identify shows its n and c; the
 * record has no field for them, so bringup() reads the first stage again
 * through read, after the pins (no write), when it has no n yet. */
void opxy_device_fingerprint(struct opxy_master *m, wb_flash_read_fn read, void *ctx);
/* S-18.002, S-18.004 to S-14: the device's log lines (psoc_start()). */
void opxy_device_log(struct opxy_master *m);
/* S-01.003: the entry after start-up, both roles. */
void opxy_main(void);
void opxy_master_main(struct opxy_master *m);
/* S-05's master ops (m->handoff), as opxy_master_main() sets them; public
 * for the host's tests. */
void opxy_master_handoff(struct opxy_master *m);

/*
 * S-05.045, S-10c.136: a RAM start from held mode of len bytes at img (a
 * host's image, checked by S-05.024 already). With a second CPU the image
 * goes first to the slave's staging area over the raised link (S-09.084),
 * progress(m, done, len) after each piece; then s05_master_ram_start() on
 * a copy at the staging area. Nothing is written to the SPI flash or the
 * eMMC. Returns only on a failure, with its cause; the bridge may then be
 * gone (the slave released, or lost).
 */
enum s05_fail opxy_ram_start(struct opxy_master *m, const uint8_t *img, uint32_t len,
			     void (*progress)(struct opxy_master *m, uint32_t done,
					      uint32_t total));
/* S-07.054's usb_msc hook: USB for the battery wait's loop, then the start
 * log's mark (S-02.095). Public for the host's tests. */
void opxy_battery_usb(void *ctx, bool on);
void opxy_slave_main(struct opxy_slave *s);
/*
 * S-13b.050-.059, S-03.008, S-03.009, then S-12's volume and the S-09
 * server's store: the slave's storage, after the DDR check. Public for
 * the host's tests.
 */
void opxy_slave_storage(struct opxy_slave *s);
/* opxy_storage_user_bd() of the slave's storage, for the host's tests. */
void opxy_slave_user_bd(struct opxy_slave *s, struct wb_blockdev *bd);

/*
 * The storage of st on hw for dev (src/board/storage/storage.c): the bring-up
 * of S-13b.051 when bring_up (none in the test OS's slave, which waits for
 * the master's word), the volume added, and st->store's eMMC, file, read,
 * erase-group and boot-size ops. The other store ops are the caller's.
 */
void opxy_storage_init(struct opxy_storage *st, struct opxy_hw *hw,
		       const struct wb_device *dev, bool bring_up);
/* S-13b.051, S-13b.057: the bring-up, at most OPXY_EMMC_TRIES times. */
bool opxy_storage_up(struct opxy_storage *st);
/* The eMMC as a bring-up left it (up or not): its ops and geometry. */
void opxy_storage_start(struct opxy_storage *st, bool up);
/* S-03.009's switches made, after a wake when one is due. */
bool opxy_storage_features(struct opxy_storage *st);
/* S-03.007: the volume usable, the user area selected; else ENODEV. */
bool opxy_storage_volume_usable(const struct opxy_storage *st, uint32_t *err);
/* The volume's file state (wire_s09) for a staging of /os.ldr. */
struct wire_s09;
struct wire_s09 *opxy_storage_files(void);
/* The volume added on an eMMC brought up by the test OS's word. */
void opxy_storage_testos_volume(struct opxy_storage *st);
/*
 * The user area as yaffs2's block device (S-12), on st's eMMC ops while
 * the user area is selected. Its chunks go as reliable writes through
 * st->emmc_more (S-12.060); its erase is the eMMC's (S-12.042), or none in
 * a YAFFS_ZERO_ERASE=1 build. Public for the host's tests.
 */
void opxy_storage_user_bd(struct opxy_storage *st, struct wb_blockdev *bd);
/* S-05.037: the MSI controller closed for the kernel call, on a CPU that
 * boots with emmc-on-main; nothing is sent to the eMMC. */
int opxy_storage_close(struct opxy_storage *st);

/* Held mode on the master (src/board/ui/held.c). */
void opxy_held(void *ctx, const struct boot_held *h);
/* Its service loop (boot_held_ops.service), which does not return; public
 * for the host's tests. */
void opxy_held_service(void *ctx, const struct boot_held *h);
/* Its PSoC link: the transmitter on UART0's status interrupt (DMA11's ring
 * receives, S-13b.070), and what a long operation left read before the
 * menu's keys act again (s15_menu_held()). */
void opxy_held_psoc(struct opxy_master *m);
int opxy_held_settle(struct opxy_master *m);
/* S-07.088, S-15.208: while the Battery page shows, its values read from
 * the PSoC (the report and the USB supply each second, the gauge's
 * capacities every 5 s, all at once as it opens) and given to the menu;
 * S07_POWEROFF when a reply started a power-off. */
int opxy_held_battery(struct opxy_master *m);
/* S-15.013 before the first screen: every PSoC message that arrived is
 * handled, then the keys S-07 knows down go to the menu as down
 * (s15_menu_keys_down()); S07_POWEROFF when a power-off came. */
int opxy_held_keys_before(struct opxy_master *m);
/* S-15.015, the menus' keys_read (waffle/ui/menu.h); ctx: the master. */
bool opxy_held_keys_read(void *ctx);
/* S-11.080 (src/board/install/install.c): this boot found the state 0xAB0D.
 * Sets it to 0 and runs nothing; before the Nordic link's first use. */
void opxy_install_interrupted(struct opxy_master *m);

/*
 * S-05.025, S-15.180 (src/board/ui/prompt.c, a build with the prompt):
 * the boot master's boot_prompt op. The prompt's frame, lit by the early
 * logo's 0x51 {3C 80 02}; while it waits the PSoC's messages are handled
 * (S-07.076), nothing is written and no bridge request is made. Returns BOOT_PROMPT_START or BOOT_PROMPT_HELD;
 * a power-off the PSoC reports does not return (S-07.051).
 */
int opxy_boot_prompt(void *ctx);

/* S-05.004: send what is queued for the PSoC before the load; the UART
 * moves bytes only when serviced, and the teardown disables it. A loss
 * the receiver counted is logged first (opxy_psoc_rx_report()). */
int opxy_psoc_drain(struct opxy_master *m);
/* S-13b.070: UART0 for the PSoC link, receiving through DMA11's ring. */
int opxy_psoc_uart_open(struct opxy_master *m);
/* S-13b.070, S-14: one line when the PSoC link's receiver counted an
 * overrun, a lost or possibly lost ring, or a DMA error since the last. */
void opxy_psoc_rx_report(struct opxy_master *m);

/* S-05 on the target (src/board/boot/handover.c). */
void opxy_teardown_master(void *ctx);
void opxy_teardown_slave(void *ctx);
/* S-05.020 step 3: the slave's ready line PA4 at the end of its server, a
 * GPIO driven low until its OS takes it (OPXY_HO_PA4_SPI2: to SPI2). */
void opxy_ho_leave_pa4(void);
/*
 * S-05.032 on the master, after a release reply of 0: PA6 low (the slave's
 * server stopped), then high (its OS started), within T_OSSTART. The high is
 * read from PINT0's latch, so a pulse of any width counts. 0 when it came
 * (at once with OPXY_HO_NO_OS_WAIT or OPXY_HO_STAY), -1 when the bound ran
 * out.
 */
int opxy_os_wait(struct opxy_master *m);
#define OPXY_T_OSSTART_US 20000000u	/* S-09.060: 10 s - 30 s */
/*
 * S-05.011, S-05.014: the CPLBs and caches the OS starts with, filled by the
 * teardown and installed from the reserve after the kernel returns
 * (board/boot/handover_entry.S): each side's control value, default descriptor and
 * sixteen descriptor pairs.
 */
struct opxy_ho_cache {
	uint32_t on;			/* nonzero to install */
	uint32_t ictl, idflt;
	uint32_t icplb[16][2];		/* data, address */
	uint32_t dctl, ddflt;
	uint32_t dcplb[16][2];
};
extern struct opxy_ho_cache opxy_ho_cache;
/* The table opxy_ho_cache is filled from (S-05.031's pages), for the tests. */
extern const struct wb_cplb opxy_ho_icplb[];
extern const struct wb_cplb opxy_ho_dcplb[];
extern const unsigned opxy_ho_n_icplb, opxy_ho_n_dcplb;
/* Install opxy_ho_cache, then wait for the DDR controller to be idle
 * (S-05.016); from the reserve, after the kernel returns. */
void opxy_ho_finish(void);
/* S-05.014: SP, FP and the vectors the OS gets, set by the teardown. */
extern struct opxy_os_entry opxy_handover_os;
void opxy_kernel_call(void *ctx, uint32_t config_addr);
uint32_t opxy_read_svect0(void *ctx);
void opxy_jump(void *ctx, uint32_t entry);
/* The configuration block in the handover reserve, built (S-05.008). */
uint32_t opxy_handover_config(void);
/* S-05.009: the load function the block names (cfg: the block); 0 on success. */
uint32_t opxy_load_fn(uint32_t cfg);
/* S-01.014: the staging area. */
#define OPXY_STAGING 0x8A000000u

/*
 * Hooks into the drivers. Each has a weak default (board/boot/main.c) that does
 * nothing; the driver, when linked, overrides it.
 */
/* S-05.004, S-13c: the hand-over frame and the OS's frame memory. True
 * when the panel's last frame was the hand-over frame already, so none was
 * sent. */
bool opxy_display_boot_logo(void);
/* S-05.004: the early logo frame, with the run's one
 * initialization and the gamma load, before the slave's stream; false
 * without a display. */
bool opxy_display_early_logo(void);
void opxy_display_dma_take(void);
/* S-13c.021 via S-01.019: the panel reset handshake taken at entry. */
void opxy_display_handshake(uint32_t xmod, uint32_t ymod);
/* S-01.023: the panel as the front left it, on, at its reset time. */
void opxy_display_adopt(uint32_t reset_ms);
/* S-05.016, S-10a.030: USB detached, stopped and its PHY off
 * (src/board/usb/usb.c). */
void opxy_usb_stop(void);

/* S-13a.061: the hard reset of S-04.028, either role; never returns. */
#define OPXY_WDOG_COUNT 20000000u	/* informative: 200 ms */
void opxy_hard_reset(void);

/* S-16.104 fatal halt: the record, then nothing more. */
void opxy_fatal(enum s04_fatal_cause cause);

#endif /* WAFFLE_BOARD_BOOT_H */
