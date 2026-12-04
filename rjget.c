// rjget - fetches a file over HTTP, from the CLI. Ram Jam 2026.
// Copyright (c) 2026 RamJam - MIT license, see the file LICENSE.
//
//   rjget URL [TO file] [RESUME] [QUIET]
//
// Needs Kickstart 2.04+ and a TCP/IP stack with bsdsocket.library (AmiTCP, Miami, Genesis,
// Roadshow...). Plain HTTP only: no TLS. The file goes to disk as it arrives, so its size
// does not matter. Ctrl-C stops it; RESUME goes on from what is already there.
//
// No C library: only exec, dos and bsdsocket. Built with m68k-amiga-elf-gcc + elf2hunk
// for the 68000.

#include <exec/types.h>
#include <exec/execbase.h>
#include <dos/dos.h>
#include <dos/rdargs.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <utility/tagitem.h>

struct ExecBase* SysBase;
struct DosLibrary* DOSBase;
struct Library* SocketBase;

// bsdsocket.library: the little of it we use, declared here (its headers want a C library's)
#define AF_INET 2
#define SOCK_STREAM 1
#define SBTM_SETVAL_BREAKMASK (TAG_USER | (1 << 1) | 1)   // SBTM_SETVAL(SBTC_BREAKMASK)
struct sockaddr_in {
	UBYTE sin_len, sin_family;
	UWORD sin_port;
	ULONG sin_addr;
	UBYTE sin_zero[8];
};
struct hostent {
	char* h_name;
	char** h_aliases;
	LONG h_addrtype, h_length;
	char** h_addr_list;
};

// a call: the offset in the library, then what goes into d0, d1, d2 and a0. -> d0
static LONG __attribute__((noinline)) bsd(LONG d0, LONG d1, LONG d2, APTR a0, LONG offset) {
	register struct Library* _a6 __asm("a6") = SocketBase;
	register LONG _d0 __asm("d0") = d0;
	register LONG _d1 __asm("d1") = d1;
	register LONG _d2 __asm("d2") = d2;
	register APTR _a0 __asm("a0") = a0;
	register LONG _a1 __asm("a1") = offset;
	__asm volatile("jsr 0(%%a6,%%a1.l)"
		: "+r"(_d0), "+r"(_d1), "+r"(_a0), "+r"(_a1)
		: "r"(_a6), "r"(_d2)
		: "fp0", "fp1", "cc", "memory");
	return _d0;
}
#define socket(domain, type, protocol) bsd(domain, type, protocol, 0, -30)
#define connect(s, name, len)          bsd(s, len, 0, name, -54)
#define send(s, data, len, flags)      bsd(s, len, flags, data, -66)
#define recv(s, data, len, flags)      bsd(s, len, flags, data, -78)
#define CloseSocket(s)                 bsd(s, 0, 0, 0, -120)
#define Errno()                        bsd(0, 0, 0, 0, -162)
#define inet_addr(text)                ((ULONG)bsd(0, 0, 0, text, -180))
#define gethostbyname(text)            ((struct hostent*)bsd(0, 0, 0, text, -210))
#define SocketBaseTagList(tags)        bsd(0, 0, 0, tags, -294)

static const char version[] __attribute__((used)) = "$VER: rjget 1.0 (28.11.2026) Ram Jam";

#define TEMPLATE "URL/A,TO,RESUME/S,QUIET/S"
enum { ARG_URL, ARG_TO, ARG_RESUME, ARG_QUIET, ARG_COUNT };

#define HDRSIZE 4096
#define BUFSIZE 16384
#define MAXHOST 128
#define MAXPATH 1024
#define MAXREDIRECT 5

static char hdr[HDRSIZE + 1];
static char buf[BUFSIZE];
static char request[MAXPATH + MAXHOST + 256];
static char host[MAXHOST], path[MAXPATH], name[108];
static LONG port;
static BOOL quiet;

// what the compiler may ask for
__attribute__((optimize("no-tree-loop-distribute-patterns")))
void* memcpy(void* dest, const void* src, unsigned long len) {
	char* d = dest;
	const char* s = src;
	while (len--) *d++ = *s++;
	return dest;
}
__attribute__((optimize("no-tree-loop-distribute-patterns")))
void* memset(void* dest, int val, unsigned long len) {
	char* d = dest;
	while (len--) *d++ = val;
	return dest;
}
__attribute__((optimize("no-tree-loop-distribute-patterns")))
unsigned long strlen(const char* s) {
	unsigned long n = 0;
	while (*s++) n++;
	return n;
}

// 32 bit multiply and divide for the 68000 (there is no libgcc to take them from)
unsigned long __mulsi3(unsigned long a, unsigned long b) {
	UWORD al = a, ah = a >> 16, bl = b, bh = b >> 16;
	return (ULONG)al * bl + (((ULONG)ah * bl + (ULONG)al * bh) << 16);
}
static ULONG divmod(ULONG n, ULONG d, ULONG* rest) {
	ULONG q = 0, r = 0;
	int i;
	for (i = 0; i < 32; i++) {
		r = (r << 1) | (n >> 31);
		n <<= 1;
		q <<= 1;
		if (r >= d) {
			r -= d;
			q |= 1;
		}
	}
	*rest = r;
	return q;
}
unsigned long __udivsi3(unsigned long n, unsigned long d) {
	ULONG r;
	return divmod(n, d, &r);
}
unsigned long __umodsi3(unsigned long n, unsigned long d) {
	ULONG r;
	divmod(n, d, &r);
	return r;
}

static void say(const char* fmt, LONG a, LONG b, LONG c, LONG d) {
	LONG args[4] = { a, b, c, d };
	VPrintf((STRPTR)fmt, args);
	Flush(Output());
}

static char lower(char c) {
	return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

// does s start with the (lower case) word w? -> what follows it, or 0
static const char* starts(const char* s, const char* w) {
	while (*w) {
		if (lower(*s++) != *w++) return 0;
	}
	return s;
}

static char* append(char* d, const char* s) {
	while (*s) *d++ = *s++;
	*d = 0;
	return d;
}

static char* number(char* d, ULONG n) {
	char t[12];
	int i = 0;
	do {
		t[i++] = '0' + n % 10;
		n /= 10;
	} while (n);
	while (i) *d++ = t[--i];
	*d = 0;
	return d;
}

static const char* digits(const char* s, ULONG* n) {
	*n = 0;
	while (*s == ' ' || *s == '\t') s++;
	while (*s >= '0' && *s <= '9') *n = *n * 10 + (*s++ - '0');
	return s;
}

// "http://host[:port]/path" (or without the "http://") -> host, port, path. FALSE: not for us
static BOOL parse(const char* url) {
	const char* p;
	int n = 0;
	if (starts(url, "https://")) {
		say("rjget: https is not supported, only http\n", 0, 0, 0, 0);
		return FALSE;
	}
	if ((p = starts(url, "http://"))) url = p;
	while (*url && *url != '/' && *url != ':' && n < MAXHOST - 1) host[n++] = *url++;
	host[n] = 0;
	port = 80;
	if (*url == ':') {
		ULONG v;
		url = digits(url + 1, &v);
		port = v;
	}
	if (!n || (*url && *url != '/') || port < 1 || port > 65535) {
		say("rjget: I do not understand that URL\n", 0, 0, 0, 0);
		return FALSE;
	}
	n = 0;
	if (!*url) path[n++] = '/';
	while (*url && n < MAXPATH - 1) path[n++] = *url++;
	path[n] = 0;
	return TRUE;
}

// the file's name, from the path: what is after its last '/', up to a '?'
static void filename(void) {
	const char* p = path;
	const char* last = path;
	int n = 0;
	for (; *p && *p != '?'; p++) {
		if (*p == '/') last = p + 1;
	}
	while (last < p && n < (int)sizeof(name) - 1) {
		char c = *last++;
		name[n++] = c == ':' ? '_' : c;
	}
	name[n] = 0;
	if (!n) append(name, "index.html");
}

static BOOL stopped(void) {
	return (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) != 0;
}

// -> the connected socket, or -1
static LONG dial(void) {
	struct sockaddr_in sa;
	struct hostent* he;
	LONG s;
	memset(&sa, 0, sizeof(sa));
	sa.sin_len = sizeof(sa);
	sa.sin_family = AF_INET;
	sa.sin_port = port;
	sa.sin_addr = inet_addr((STRPTR)host);
	if (sa.sin_addr == 0xffffffff) {
		if (!quiet) say("Looking up %s...\n", (LONG)host, 0, 0, 0);
		he = gethostbyname((STRPTR)host);
		if (!he || !he->h_addr_list || !he->h_addr_list[0]) {
			say("rjget: cannot find the host %s\n", (LONG)host, 0, 0, 0);
			return -1;
		}
		memcpy(&sa.sin_addr, he->h_addr_list[0], sizeof(sa.sin_addr));
	}
	s = socket(AF_INET, SOCK_STREAM, 0);
	if (s < 0) {
		say("rjget: no socket (error %ld)\n", Errno(), 0, 0, 0);
		return -1;
	}
	if (!quiet) say("Connecting to %s, port %ld...\n", (LONG)host, port, 0, 0);
	if (connect(s, &sa, sizeof(sa)) < 0) {
		say("rjget: cannot connect to %s (error %ld)\n", (LONG)host, Errno(), 0, 0);
		CloseSocket(s);
		return -1;
	}
	return s;
}

static BOOL sendall(LONG s, const char* data, LONG len) {
	while (len > 0) {
		LONG n = send(s, (APTR)data, len, 0);
		if (n <= 0) return FALSE;
		data += n;
		len -= n;
	}
	return TRUE;
}

// the value of a header line ("content-length:"...) in hdr, or 0
static const char* header(const char* word) {
	const char* p = hdr;
	while (*p) {
		const char* v = starts(p, word);
		if (v) {
			while (*v == ' ' || *v == '\t') v++;
			return v;
		}
		while (*p && *p != '\n') p++;
		if (*p) p++;
	}
	return 0;
}

static ULONG ticks(void) {
	struct DateStamp ds;
	DateStamp(&ds);
	return (ULONG)ds.ds_Minute * 3000 + ds.ds_Tick;
}

static void progress(ULONG got, ULONG total, ULONG started, ULONG from) {
	ULONG t = ticks() - started;
	ULONG rate = t ? (got - from) / 1024 * 50 / t + (got - from) % 1024 * 50 / 1024 / t : 0;   // KB/s
	if (total)
		say("\r%lu of %lu bytes, %lu%%, %lu KB/s   ", got, total, total >= 100 ? got / (total / 100) : 100, rate);
	else
		say("\r%lu bytes, %lu KB/s   ", got, rate, 0, 0);
}

static LONG fetch(const char* url, const char* to, BOOL resume) {
	LONG rc = RETURN_FAIL;
	LONG s = -1;
	BPTR file = 0;
	int redirects = 0;
	ULONG offset = 0, total = 0, got = 0, status = 0, started, shown;
	LONG used, body, n;
	char* p;
	const char* v;
	BOOL show;

	if (!parse(url)) return RETURN_FAIL;
	if (!to) {
		filename();
		to = name;
	}
	if (resume) {                                     // how much of it is already here?
		BPTR old = Open((STRPTR)to, MODE_OLDFILE);
		if (old) {
			Seek(old, 0, OFFSET_END);
			offset = Seek(old, 0, OFFSET_BEGINNING);
			Close(old);
		}
	}

	for (;;) {
		s = dial();
		if (s < 0) goto out;
		p = append(request, "GET ");
		p = append(p, path);
		p = append(p, " HTTP/1.0\r\nHost: ");
		p = append(p, host);
		if (port != 80) {
			*p++ = ':';
			p = number(p, port);
		}
		p = append(p, "\r\nUser-Agent: rjget/1.0 (AmigaOS)\r\nAccept: */*\r\nConnection: close\r\n");
		if (offset) {
			p = append(p, "Range: bytes=");
			p = number(p, offset);
			p = append(p, "-\r\n");
		}
		p = append(p, "\r\n");
		if (!sendall(s, request, p - request)) {
			say("rjget: cannot send the request (error %ld)\n", Errno(), 0, 0, 0);
			goto out;
		}

		used = 0;                                         // the answer's header, up to the empty line
		body = -1;
		while (body < 0) {
			LONG i;
			if (used >= HDRSIZE) {
				say("rjget: the server's answer makes no sense\n", 0, 0, 0, 0);
				goto out;
			}
			n = recv(s, hdr + used, HDRSIZE - used, 0);
			if (n <= 0) {
				if (stopped()) goto broken;
				say("rjget: the server closed the connection (error %ld)\n", Errno(), 0, 0, 0);
				goto out;
			}
			used += n;
			for (i = 0; i + 1 < used && body < 0; i++) {
				if (hdr[i] == '\n' && hdr[i + 1] == '\n') body = i + 2;
				else if (hdr[i] == '\n' && i + 2 < used && hdr[i + 1] == '\r' && hdr[i + 2] == '\n') body = i + 3;
			}
		}
		{
			char c = hdr[body];                           // (the header as a string of its own, for a moment)
			hdr[body] = 0;
			status = 0;
			if ((v = starts(hdr, "http/"))) {
				while (*v && *v != ' ') v++;
				digits(v, &status);
			}
			total = 0;
			if ((v = header("content-length:"))) digits(v, &total);
			v = header("location:");
			if (status >= 301 && status <= 308 && status != 304 && status != 305 && status != 306 && v) {
				static char where[MAXPATH + MAXHOST];
				int k = 0;
				while (*v && *v != '\r' && *v != '\n' && k < (int)sizeof(where) - 1) where[k++] = *v++;
				where[k] = 0;
				CloseSocket(s);
				s = -1;
				if (++redirects > MAXREDIRECT) {
					say("rjget: too many redirections\n", 0, 0, 0, 0);
					goto out;
				}
				if (!quiet) say("Redirected to %s\n", (LONG)where, 0, 0, 0);
				if (where[0] == '/') {                    // (the same host)
					memcpy(path, where, k + 1);
				} else if (!parse(where))
					goto out;
				continue;
			}
			hdr[body] = c;
		}
		break;
	}

	if (status == 416 && offset) {
		say("%s is already complete (%lu bytes)\n", (LONG)to, offset, 0, 0);
		rc = RETURN_OK;
		goto out;
	}
	if (status != 200 && status != 206) {
		char* e = hdr;
		while (*e && *e != '\r' && *e != '\n') e++;
		*e = 0;
		say("rjget: the server says: %s\n", (LONG)hdr, 0, 0, 0);
		goto out;
	}
	if (status == 206 && offset) {                        // the rest of it: after what is there
		file = Open((STRPTR)to, MODE_OLDFILE);
		if (file) Seek(file, 0, OFFSET_END);
		if (total) total += offset;
		got = offset;
		if (!quiet) say("Resuming %s at %lu bytes\n", (LONG)to, offset, 0, 0);
	} else {
		if (offset && !quiet) say("The server does not resume: starting again\n", 0, 0, 0, 0);
		offset = 0;
		file = Open((STRPTR)to, MODE_NEWFILE);
		if (!quiet) say("Saving to %s\n", (LONG)to, 0, 0, 0);
	}
	if (!file) {
		say("rjget: cannot open %s (error %ld)\n", (LONG)to, IoErr(), 0, 0);
		goto out;
	}

	show = !quiet && IsInteractive(Output());
	started = shown = ticks();
	n = used - body;                                      // (what came along with the header)
	p = hdr + body;
	for (;;) {
		if (n > 0) {
			if (Write(file, p, n) != n) {
				if (show) say("\n", 0, 0, 0, 0);
				say("rjget: cannot write to %s (error %ld)\n", (LONG)to, IoErr(), 0, 0);
				goto out;
			}
			got += n;
			if (show && ticks() - shown >= 25) {
				shown = ticks();
				progress(got, total, started, offset);
			}
		}
		if (total && got >= total) break;
		if (stopped()) goto broken;
		n = recv(s, buf, BUFSIZE, 0);
		p = buf;
		if (n == 0) break;
		if (n < 0) {
			if (stopped()) goto broken;
			if (show) say("\n", 0, 0, 0, 0);
			say("rjget: the connection broke (error %ld)\n", Errno(), 0, 0, 0);
			rc = RETURN_ERROR;
			goto partial;
		}
	}
	if (show) {
		progress(got, total, started, offset);
		say("\n", 0, 0, 0, 0);
	}
	if (total && got < total) {
		say("rjget: the server stopped early\n", 0, 0, 0, 0);
		rc = RETURN_ERROR;
		goto partial;
	}
	if (!quiet) say("%s: %lu bytes\n", (LONG)to, got, 0, 0);
	rc = RETURN_OK;
	goto out;

broken:
	say("\n*** Break\n", 0, 0, 0, 0);
	rc = RETURN_WARN;
	if (!file) goto out;
partial:
	say("%lu bytes of %s are saved: RESUME goes on from there\n", got, (LONG)to, 0, 0);
out:
	if (file) Close(file);
	if (s >= 0) CloseSocket(s);
	return rc;
}

static void usage(void) {
	say("rjget 1.0 - fetches a file over HTTP (no https). Ram Jam in 2026\n"
	    "Usage: rjget URL [TO file] [RESUME] [QUIET]\n"
	    "  URL     http://host[:port]/path  (in quotes if it has a ? or a =)\n"
	    "  TO      where to save it; without it, the URL's name in the current directory\n"
	    "  RESUME  go on from what is already saved\n"
	    "  QUIET   say nothing unless something goes wrong\n"
	    "Ctrl-C stops it.\nrjget needs a TCP/IP stack running (bsdsocket.library).\n", 0, 0, 0, 0);
}

static BOOL wantshelp(const char* s) {
	const char* e;
	return ((e = starts(s, "help")) && !*e) || ((e = starts(s, "-h")) && !*e) || ((e = starts(s, "--help")) && !*e);
}

__attribute__((used)) __attribute__((section(".text.unlikely"))) LONG _start(void) {
	LONG rc = RETURN_FAIL;
	SysBase = *(struct ExecBase**)4;
	DOSBase = (struct DosLibrary*)OpenLibrary((STRPTR)"dos.library", 37);
	if (!DOSBase) return RETURN_FAIL;
	{
		LONG args[ARG_COUNT] = { 0, 0, 0, 0 };
		struct RDArgs* rd = ReadArgs((STRPTR)TEMPLATE, args, 0);
		if (!rd) {
			PrintFault(IoErr(), (STRPTR)"rjget");
			usage();
		} else if (wantshelp((const char*)args[ARG_URL])) {
			usage();
			rc = RETURN_OK;
			FreeArgs(rd);
		} else {
			SocketBase = OpenLibrary((STRPTR)"bsdsocket.library", 3);
			if (!SocketBase)
				say("rjget: no bsdsocket.library: is the TCP/IP stack running?\n", 0, 0, 0, 0);
			else {
				struct TagItem tags[2];
				tags[0].ti_Tag = SBTM_SETVAL_BREAKMASK;         // Ctrl-C gets out of a waiting call
				tags[0].ti_Data = SIGBREAKF_CTRL_C;
				tags[1].ti_Tag = TAG_DONE;
				tags[1].ti_Data = 0;
				SocketBaseTagList(tags);
				quiet = args[ARG_QUIET] != 0;
				rc = fetch((const char*)args[ARG_URL], (const char*)args[ARG_TO], args[ARG_RESUME] != 0);
				CloseLibrary(SocketBase);
			}
			FreeArgs(rd);
		}
	}
	CloseLibrary((struct Library*)DOSBase);
	return rc;
}
