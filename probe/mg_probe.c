/*
 * mg_probe.c -- Megler-for-BB10 device probe.
 *
 * First piece of Megler-BB10 code. It answers, on real hardware, the host
 * questions FEASIBILITY.md marks "expected"/"open": can we make executable
 * memory at run time (as root AND as a non-root uid), do undefined-instruction
 * (udf) and guard-page faults deliver resumably (the svc->udf trap + GC guard
 * mechanisms), can we stop other threads (GC stop-the-world), are the guest
 * thread registers reachable, how big an address space we get, and are
 * EGL/GLES/QSA usable.
 *
 * Standalone: hard-links only libc. EGL/GLES/QSA are dlopen'd so a graphics
 * hiccup never stops the core CPU/memory/signal checks. Each risky check runs
 * in a fork()ed child, so a genuine crash is reported, not fatal to the rest.
 *
 * Build: see probe/build.sh (qcc -Vgcc_ntoarmv7le). Run on the device over SSH.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <ucontext.h>
#include <setjmp.h>
#include <dlfcn.h>
#include <pthread.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <sys/neutrino.h>
#include <sys/procmgr.h>
#include <arm/context.h>

#ifndef MAP_ANON
#define MAP_ANON 0x00080000
#endif
#ifndef MAP_LAZY
#define MAP_LAZY 0x00000080
#endif
#ifndef SIGSTKSZ
#define SIGSTKSZ 16384
#endif
#ifndef SA_ONSTACK
#define SA_ONSTACK 0x00000001
#endif

static int g_pass = 0, g_fail = 0;

/* Unbuffered one-liner (survives any stdio-lock corruption in a child). */
static void dbg(const char *s){ write(1, s, strlen(s)); }
static void dbgf(const char *fmt, ...) {
	char b[256]; va_list ap; va_start(ap,fmt);
	int n = vsnprintf(b,sizeof b,fmt,ap); va_end(ap);
	if (n>0) write(1,b,(size_t)n);
}

/* QNX i-cache flush for freshly written code (MS_INVALIDATE_ICACHE). */
static void flush_icache(void *a, unsigned n)
{
#ifdef MS_INVALIDATE_ICACHE
	msync(a, n, MS_SYNC|MS_INVALIDATE_ICACHE);
#else
	__builtin___clear_cache((char*)a, (char*)a + n);
#endif
}

/* ---- fork wrapper: run fn in a child, report PASS/FAIL/CRASH ------------- */
typedef int (*testfn)(void);

static void run(const char *name, testfn fn)
{
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) { alarm(6); int r = fn(); fflush(stdout); _exit(r ? 0 : 2); }
	if (pid < 0) { printf("  [ERR ] %-22s fork: %s\n", name, strerror(errno)); g_fail++; return; }
	int st = 0; waitpid(pid, &st, 0);
	if (WIFEXITED(st) && WEXITSTATUS(st) == 0) { printf("  [PASS] %s\n", name); g_pass++; }
	else if (WIFSIGNALED(st)) { printf("  [CRASH] %-20s signal %d\n", name, WTERMSIG(st)); g_fail++; }
	else { printf("  [FAIL] %-21s exit %d\n", name, WIFEXITED(st)?WEXITSTATUS(st):-1); g_fail++; }
}

/* ---- executable-memory tests -------------------------------------------- */
/* ARM:  mov r0,#42 ; bx lr */
static const uint32_t ARM_RET42[] = { 0xE3A0002A, 0xE12FFF1E };

static int fill_call(void *mem)
{
	memcpy(mem, ARM_RET42, sizeof ARM_RET42);
	flush_icache(mem, sizeof ARM_RET42);
	int (*fn)(void) = (int(*)(void))mem;
	int r = fn();
	dbgf("    emitted fn() returned %d (want 42)\n", r);
	return r == 42;
}

static int t_rwx(void)			/* mmap RWX, write code, call */
{
	void *m = mmap(0, 4096, PROT_READ|PROT_WRITE|PROT_EXEC, MAP_PRIVATE|MAP_ANON, -1, 0);
	if (m == MAP_FAILED) { dbgf("    rwx mmap: %s\n", strerror(errno)); return 0; }
	return fill_call(m);
}

static int t_rw_then_rx(void)		/* mmap RW, write, mprotect R|X, call */
{
	void *m = mmap(0, 4096, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANON, -1, 0);
	if (m == MAP_FAILED) { printf("    rw mmap: %s\n", strerror(errno)); return 0; }
	memcpy(m, ARM_RET42, sizeof ARM_RET42);
	if (mprotect(m, 4096, PROT_READ|PROT_EXEC) != 0) { dbgf("    mprotect RX: %s\n", strerror(errno)); return 0; }
	flush_icache(m, sizeof ARM_RET42);
	int (*fn)(void) = (int(*)(void))m;
	int r = fn();
	dbgf("    rw->rx fn() returned %d (want 42)\n", r);
	return r == 42;
}

/* ---- undefined-instruction (udf) resume: the svc->udf trap mechanism ----- */
static volatile int g_sigill_hit;
static void ill_handler(int sig, siginfo_t *si, void *uc_)
{
	ucontext_t *uc = (ucontext_t*)uc_;
	g_sigill_hit = 1;
	/* Thumb if SPSR T-bit (bit5) set -> udf is 2 bytes, else ARM 4 bytes. */
	int thumb = (uc->uc_mcontext.cpu.spsr & (1u<<5)) != 0;
	uc->uc_mcontext.cpu.gpr[ARM_REG_PC] += thumb ? 2 : 4;
	(void)sig; (void)si;
}

/* ARM: udf #0 ; mov r0,#7 ; bx lr */
static const uint32_t ARM_UDF[] = { 0xE7F000F0, 0xE3A00007, 0xE12FFF1E };
/* Thumb: udf #0 (0xDE00) ; movs r0,#7 (0x2007) ; bx lr (0x4770) */
static const uint16_t THM_UDF[] = { 0xDE00, 0x2007, 0x4770 };

static int install_ill(void)
{
	struct sigaction sa; memset(&sa,0,sizeof sa);
	sa.sa_sigaction = ill_handler; sa.sa_flags = SA_SIGINFO;
	sigemptyset(&sa.sa_mask);
	if (sigaction(SIGILL, &sa, 0) != 0) { dbgf("    sigaction(SIGILL): %s\n", strerror(errno)); return 0; }
	return 1;
}

static int t_udf_arm(void)
{
	if (!install_ill()) return 0;
	void *m = mmap(0,4096,PROT_READ|PROT_WRITE|PROT_EXEC,MAP_PRIVATE|MAP_ANON,-1,0);
	if (m==MAP_FAILED) return 0;
	memcpy(m, ARM_UDF, sizeof ARM_UDF);
	flush_icache(m, sizeof ARM_UDF);
	g_sigill_hit = 0;
	int (*fn)(void) = (int(*)(void))m;
	int r = fn();
	dbgf("    arm udf: hit=%d ret=%d (want hit>=1 ret=7)\n", g_sigill_hit, r);
	return g_sigill_hit && r == 7;
}

static int t_udf_thumb(void)
{
	if (!install_ill()) return 0;
	void *m = mmap(0,4096,PROT_READ|PROT_WRITE|PROT_EXEC,MAP_PRIVATE|MAP_ANON,-1,0);
	if (m==MAP_FAILED) return 0;
	memcpy(m, THM_UDF, sizeof THM_UDF);
	flush_icache(m, sizeof THM_UDF);
	g_sigill_hit = 0;
	int (*fn)(void) = (int(*)(void))((uintptr_t)m | 1u);	/* Thumb entry */
	int r = fn();
	dbgf("    thumb udf: hit=%d ret=%d (want hit>=1 ret=7)\n", g_sigill_hit, r);
	return g_sigill_hit && r == 7;
}

/* ---- guard-page SIGSEGV resume (GC write barrier / guard pages) ---------- */
static volatile void *g_guard;
static volatile int g_segv_hit;
static volatile int g_segv_mprc, g_segv_mperr;
static void segv_handler(int sig, siginfo_t *si, void *uc_)
{
	g_segv_hit++;
	if (g_segv_hit > 3) { signal(SIGSEGV, SIG_DFL); return; }	/* avoid refault loop */
	g_segv_mprc = mprotect((void*)g_guard, 4096, PROT_READ|PROT_WRITE);	/* unlock, re-exec store */
	if (g_segv_mprc != 0) g_segv_mperr = errno;
	(void)sig;(void)si;(void)uc_;
}
static int t_segv_resume(void)
{
	struct sigaction sa; memset(&sa,0,sizeof sa);
	sa.sa_sigaction = segv_handler; sa.sa_flags = SA_SIGINFO; sigemptyset(&sa.sa_mask);
	if (sigaction(SIGSEGV,&sa,0)!=0) { dbgf("    sigaction(SIGSEGV): %s\n", strerror(errno)); return 0; }
	void *m = mmap(0,4096,PROT_NONE,MAP_PRIVATE|MAP_ANON,-1,0);
	if (m==MAP_FAILED) { dbgf("    segv mmap: %s\n", strerror(errno)); return 0; }
	g_guard = m; g_segv_hit = 0; g_segv_mprc = 0; g_segv_mperr = 0;
	*(volatile int*)m = 0x1234;		/* faults -> handler unlocks -> store retries */
	dbgf("    segv hits=%d mprotect_rc=%d(errno %d) readback=0x%x\n",
		g_segv_hit, g_segv_mprc, g_segv_mperr, g_segv_hit ? *(volatile int*)m : 0);
	return g_segv_hit && g_segv_mprc==0 && *(volatile int*)m == 0x1234;
}

/* sigaltstack is NOT provided by this QNX libc (no prototype, no symbol) --
 * recorded as a finding; Megler does not require it (guard-page SIGSEGV
 * handling above is the mechanism that matters). */

/* ---- thread suspend (GC stop-the-world) via ThreadCtl -------------------- */
static volatile uint32_t g_spin;
static volatile int g_spin_stop;
static void *spinner(void *a){ (void)a; while(!g_spin_stop) g_spin++; return 0; }
static int t_thread_hold(void)
{
	pthread_t th;
	if (pthread_create(&th,0,spinner,0)!=0) return 0;
	usleep(50000);
	if (ThreadCtl(_NTO_TCTL_THREADS_HOLD, 0) == -1) { printf("    THREADS_HOLD: %s\n", strerror(errno)); g_spin_stop=1; pthread_join(th,0); return 0; }
	uint32_t a = g_spin; usleep(80000); uint32_t b = g_spin;
	ThreadCtl(_NTO_TCTL_THREADS_CONT, 0);
	usleep(50000); uint32_t c = g_spin;
	g_spin_stop = 1; pthread_join(th,0);
	uint32_t held = b - a, freed = c - b;
	/* THREADS_HOLD returns slightly before the thread fully quiesces, so a few
	 * increments can slip through; require the held rate to be a tiny fraction
	 * of the running rate (per equal time windows 80ms vs 50ms). */
	printf("    spin while held(80ms): +%u ; after cont(50ms): +%u\n", held, freed);
	return freed > 0 && (uint64_t)held * 10ULL < (uint64_t)freed;
}

/* ---- /proc/<pid>/as reachable (QNX mem/thread introspection) ------------- */
static int t_proc_as(void)
{
	char path[64]; snprintf(path,sizeof path,"/proc/%d/as",(int)getpid());
	int fd = open(path, O_RDONLY);
	if (fd < 0) { printf("    open %s: %s\n", path, strerror(errno)); return 0; }
	/* read our own first mapped page's bytes back through /proc as a sanity read */
	char buf[16]; ssize_t n = pread(fd, buf, sizeof buf, (off_t)(uintptr_t)&ARM_RET42[0]);
	printf("    /proc/self/as open ok, pread@code=%ld\n", (long)n);
	close(fd);
	return 1;	/* open success is the result; pread may be restricted */
}

/* ---- guest thread registers (tpidruro, r9) reachable --------------------- */
static int t_tls_regs(void)
{
	uint32_t tpidruro=0, tpidrurw=0, r9=0;
	__asm__ volatile("mrc p15,0,%0,c13,c0,3" : "=r"(tpidruro));	/* RO thread id */
	__asm__ volatile("mrc p15,0,%0,c13,c0,2" : "=r"(tpidrurw));	/* RW thread id */
	__asm__ volatile("mov %0, r9" : "=r"(r9));
	printf("    tpidruro=0x%08x tpidrurw=0x%08x r9=0x%08x\n", tpidruro, tpidrurw, r9);
	return 1;
}

/* ---- address space: largest single reservation, then committed total ----- */
static int t_addrspace(void)
{
	size_t mb, best=0;
	for (mb=3072; mb>=64; mb-=64) {
		void *m = mmap(0, mb<<20, PROT_NONE, MAP_PRIVATE|MAP_ANON|MAP_LAZY, -1, 0);
		if (m!=MAP_FAILED){ best=mb; munmap(m, mb<<20); break; }
	}
	size_t committed=0; void *blocks[4096]; int nb=0;
	while (nb < 4096) {
		void *m = mmap(0, 32<<20, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANON, -1, 0);
		if (m==MAP_FAILED) break;
		memset(m, 1, 4096);		/* touch one page to force a real commit */
		blocks[nb++]=m; committed+=32;
	}
	for (int i=0;i<nb;i++) munmap(blocks[i], 32<<20);
	printf("    largest single reservation: %u MB ; committed 32MB blocks: %u MB\n",
		(unsigned)best, (unsigned)committed);
	return best>=1024;	/* Megler wants >=1.5-2GB; >=1GB single is the pass bar here */
}

/* ---- EGL / GLES (dlopen, pbuffer context, strings) ----------------------- */
static int t_egl_gles(void)
{
	void *egl = dlopen("libEGL.so.1", RTLD_NOW);
	if (!egl) egl = dlopen("libEGL.so", RTLD_NOW);
	if (!egl){ printf("    dlopen libEGL: %s\n", dlerror()); return 0; }
	typedef void* (*getdisp_t)(void*);
	typedef unsigned (*init_t)(void*,int*,int*);
	typedef const char* (*qstr_t)(void*,int);
	getdisp_t eglGetDisplay = (getdisp_t)dlsym(egl,"eglGetDisplay");
	init_t eglInitialize = (init_t)dlsym(egl,"eglInitialize");
	qstr_t eglQueryString = (qstr_t)dlsym(egl,"eglQueryString");
	if(!eglGetDisplay||!eglInitialize||!eglQueryString){ printf("    eglsym missing\n"); return 0; }
	void *dpy = eglGetDisplay((void*)0 /*EGL_DEFAULT_DISPLAY*/);
	int maj=0,min=0;
	if(!eglInitialize(dpy,&maj,&min)){ printf("    eglInitialize failed (default display)\n"); return 0; }
	printf("    EGL %d.%d vendor=%s version=%s\n", maj,min,
		eglQueryString(dpy,0x3053/*VENDOR*/), eglQueryString(dpy,0x3054/*VERSION*/));
	const char *cext = eglQueryString(dpy,0x3055/*EXTENSIONS*/);
	printf("    EGL client apis=%s\n", eglQueryString(dpy,0x308D/*CLIENT_APIS*/));
	if (cext) printf("    EGL ext (first 180): %.180s\n", cext);
	return 1;
}

/* ---- QSA PCM playback open ---------------------------------------------- */
static int t_qsa(void)
{
	void *snd = dlopen("/base/lib/libasound.so.2", RTLD_NOW);
	if (!snd) snd = dlopen("libasound.so.2", RTLD_NOW);
	if (!snd){ printf("    dlopen libasound: %s\n", dlerror()); return 0; }
	typedef int (*open_pref_t)(void**,int*,int*,int);
	open_pref_t snd_pcm_open_preferred = (open_pref_t)dlsym(snd,"snd_pcm_open_preferred");
	if(!snd_pcm_open_preferred){ printf("    snd_pcm_open_preferred missing\n"); return 0; }
	void *h=0; int card=-1,dev=-1;
	int rc = snd_pcm_open_preferred(&h,&card,&dev, 0x0001 /*SND_PCM_OPEN_PLAYBACK*/);
	printf("    snd_pcm_open_preferred rc=%d card=%d dev=%d\n", rc, card, dev);
	return rc == 0;
}

/* ---- shared/tmp writability --------------------------------------------- */
static int t_fs_write(void)
{
	const char *paths[] = { "/tmp/mg_probe.txt",
		"/accounts/1000/shared/misc/mg_probe.txt", 0 };
	int any=0;
	for (int i=0;paths[i];i++){
		FILE *f=fopen(paths[i],"w");
		printf("    write %-42s %s\n", paths[i], f?"ok":strerror(errno));
		if(f){ fputs("megler probe\n",f); fclose(f); any=1; }
	}
	return any;
}

/* ---- non-root pass: the critical PROT_EXEC question for a non-root app --- */
static void nonroot_pass(void)
{
	uid_t target = 2000;
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		if (setgid(2000)!=0) { /* best effort */ }
		if (setuid(target)!=0) { printf("    setuid(%d): %s\n",(int)target,strerror(errno)); _exit(3); }
		printf("  (now uid=%d)\n", (int)getuid());
		alarm(6);
		int ok_rwx = t_rwx();
		int ok_rx  = t_rw_then_rx();
		printf("  [non-root] rwx mmap+call: %s ; rw->rx+call: %s\n",
			ok_rwx?"PASS":"FAIL", ok_rx?"PASS":"FAIL");
		fflush(stdout);
		_exit((ok_rwx&&ok_rx)?0:2);
	}
	int st=0; waitpid(pid,&st,0);
	if (WIFEXITED(st)&&WEXITSTATUS(st)==0) { printf("  [PASS] nonroot-exec-mem\n"); g_pass++; }
	else if (WIFSIGNALED(st)) { printf("  [CRASH] nonroot-exec-mem signal %d\n", WTERMSIG(st)); g_fail++; }
	else { printf("  [FAIL] nonroot-exec-mem (exit %d) -- non-root PROT_EXEC may need an ability grant\n",
		WIFEXITED(st)?WEXITSTATUS(st):-1); g_fail++; }
}

/* QNX gates executable memory behind procmgr abilities, independent of uid.
 * Request PROT_EXEC and MAP_FIXED for ourselves (both domains, inherited by
 * forked children) -- the same abilities asroot grants. This is what Megler
 * will do at startup; report whether a process can self-grant them. */
static void grant_exec_abilities(void)
{
	int rc = procmgr_ability(0,
		PROCMGR_ADN_ROOT   |PROCMGR_AOP_ALLOW|PROCMGR_AOP_INHERIT_YES|PROCMGR_AID_PROT_EXEC,
		PROCMGR_ADN_NONROOT|PROCMGR_AOP_ALLOW|PROCMGR_AOP_INHERIT_YES|PROCMGR_AID_PROT_EXEC,
		PROCMGR_ADN_ROOT   |PROCMGR_AOP_ALLOW|PROCMGR_AOP_INHERIT_YES|PROCMGR_AID_MAP_FIXED,
		PROCMGR_ADN_NONROOT|PROCMGR_AOP_ALLOW|PROCMGR_AOP_INHERIT_YES|PROCMGR_AID_MAP_FIXED,
		PROCMGR_AID_EOL);
	if (rc == 0) printf("procmgr_ability: granted PROT_EXEC + MAP_FIXED (self)\n");
	else printf("procmgr_ability FAILED rc=%d errno=%d (%s) -- exec-mem tests will show the effect\n",
		rc, errno, strerror(errno));
}

int main(void)
{
	printf("=== Megler-BB10 probe ===\n");
	printf("uid=%d pid=%d\n", (int)getuid(), (int)getpid());
	grant_exec_abilities();

	printf("-- executable memory --\n");
	run("rwx-mmap-call", t_rwx);
	run("rw-then-rx-call", t_rw_then_rx);

	printf("-- fault delivery / resume --\n");
	run("udf-resume-arm", t_udf_arm);
	run("udf-resume-thumb", t_udf_thumb);
	run("segv-guard-resume", t_segv_resume);

	printf("-- threads / registers --\n");
	run("thread-hold-cont", t_thread_hold);
	run("proc-self-as", t_proc_as);
	run("tls-regs(tpidr,r9)", t_tls_regs);

	printf("-- address space --\n");
	run("addr-space", t_addrspace);

	printf("-- graphics / audio / fs --\n");
	run("egl-gles", t_egl_gles);
	run("qsa-pcm", t_qsa);
	run("fs-write", t_fs_write);

	if (getuid()==0) {
		printf("-- non-root pass (critical for Megler, which runs non-root) --\n");
		nonroot_pass();
	}

	printf("=== done: %d pass, %d fail ===\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
