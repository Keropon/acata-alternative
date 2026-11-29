// hddhenshin [-c] <out> <id>=<disc image>...
//
// Converts System 246/256 CD/DVD games into one HDD image: an APA disk (the
// format of the 2x6 HDD games) with one partition per disc. acata-alternative
// (iop/acata/src/image_cd.c) serves each disc to the game from its partition when
// the dongle's ACATA is started with disc image "hdd:<id>", so the game's ACCDVD
// and ACCDVDE, file reads and sector reads alike, read the HDD.
//
//   <out>         raw HDD image, or with -c the prefix of 1 GiB chunk files
//                 <out>.000, <out>.001, ... (acata-alternative file backend; all-zero
//                 chunks are left out, except the last one, which gives the disk size)
//   <id>          APA partition name, at most 11 characters (it is used as "hdd:<id>"
//                 in a 16-byte field), e.g. the game's NM id: NM00014=dgc.iso
//   <disc image>  ISO with 2048-byte sectors, or a .chd (needs chdman, $CHDMAN)
//
// Layout (see the acata-alternative README): __mbr at sector 0, then each disc in a partition whose size
// is the smallest power of two >= 128 MiB that holds it, aligned to that size; gaps
// are free APA partitions. In each disc partition, sector 0x800 holds the hddhenshin
// descriptor and the ISO starts at sector 0x2000.

#define _FILE_OFFSET_BITS 64
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <io.h>
#define fseek64 _fseeki64
#define ftell64 _ftelli64
static int truncate_file(FILE *f, int64_t size)
{
	fflush(f);
	return _chsize_s(_fileno(f), size) ? -1 : 0;
}
#else
#include <unistd.h>
#define fseek64 fseeko
#define ftell64 ftello
static int truncate_file(FILE *f, int64_t size)
{
	fflush(f);
	return ftruncate(fileno(f), (off_t)size);
}
#endif

#define SEC 512
#define MBR_LEN 0x40000u         // 128 MiB, as on the 2x6 HDDs
#define DESC 0x800u              // descriptor sector in a disc partition
#define DATA 0x2000u             // first ISO sector in a disc partition (4 MiB)
#define TYPE_MBR 0x0001
#define TYPE_DISC 0x0246         // APA type of a disc partition
#define MODVER 0x205             // hdd.irx version in the headers of the 2x6 HDDs
#define APA_MAGIC 0x00415041u    // 'APA\0'
#define CHUNK ((int64_t)1 << 30)
#define MAX_CHUNKS 128
#define MAX_SECTORS 0x0FFFFFFFu  // 28-bit LBA (acata-alternative atacmd.c)
#define MAX_PARTS 256
#define ID_MAX 11
#define COPY_BUF (1 << 20)

struct disc
{
	char id[ID_MAX + 1];
	char *file;
	int temp; // extracted from a CHD, deleted at exit
	uint32_t sectors;
};

struct part
{
	uint32_t start;
	uint32_t length;
	const char *id;
	uint16_t type;
	struct disc *disc;
};

static struct disc discs[MAX_PARTS];
static int ndiscs;
static struct part parts[MAX_PARTS];
static int nparts;
static int chunks;
static const char *out;
static FILE *files[MAX_CHUNKS];
static unsigned char now[8];

static void cleanup(void)
{
	int i;

	for ( i = 0; i < ndiscs; i += 1 )
		if ( discs[i].temp )
			remove(discs[i].file);
}

static void die(const char *fmt, const char *arg)
{
	fprintf(stderr, fmt, arg);
	fputc('\n', stderr);
	cleanup();
	exit(1);
}

static void put16(unsigned char *p, uint16_t v)
{
	p[0] = v & 0xFF;
	p[1] = v >> 8;
}

static void put32(unsigned char *p, uint32_t v)
{
	put16(p, v & 0xFFFF);
	put16(p + 2, v >> 16);
}

static uint32_t get32(const unsigned char *p)
{
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

static char *chunk_name(int chunk)
{
	static char name[4096];

	if ( chunks )
		snprintf(name, sizeof(name), "%s.%03d", out, chunk);
	else
		snprintf(name, sizeof(name), "%s", out);
	return name;
}

static FILE *target(int chunk)
{
	if ( !files[chunk] )
	{
		files[chunk] = fopen(chunk_name(chunk), "w+b");
		if ( !files[chunk] )
			die("%s: cannot create", chunk_name(chunk));
	}
	return files[chunk];
}

static int all_zero(const unsigned char *p, size_t n)
{
	while ( n-- )
		if ( *p++ )
			return 0;
	return 1;
}

// Writes data at a sector of the image; all-zero blocks are skipped (holes read as zeros).
static void write_at(uint32_t sector, const unsigned char *data, size_t len)
{
	int64_t off = (int64_t)sector * SEC;

	while ( len )
	{
		int chunk = chunks ? (int)(off / CHUNK) : 0;
		int64_t in = chunks ? off % CHUNK : off;
		size_t n = len;

		if ( chunks && (int64_t)n > CHUNK - in )
			n = (size_t)(CHUNK - in);
		if ( !all_zero(data, n) )
		{
			FILE *f = target(chunk);

			if ( fseek64(f, in, SEEK_SET) || fwrite(data, 1, n, f) != n )
				die("%s: write error", chunk_name(chunk));
		}
		off += n;
		data += n;
		len -= n;
	}
}

static void header(int i, unsigned char *h)
{
	const struct part *p = &parts[i];
	uint32_t sum;
	int k;

	memset(h, 0, 1024);
	put32(h + 0x04, APA_MAGIC);
	put32(h + 0x08, i + 1 < nparts ? parts[i + 1].start : 0);
	// the MBR's prev is the last partition
	put32(h + 0x0C, parts[i ? i - 1 : nparts - 1].start);
	strncpy((char *)h + 0x10, p->id, 32);
	put32(h + 0x40, p->start);
	put32(h + 0x44, p->length);
	put16(h + 0x48, p->type);
	memcpy(h + 0x50, now, 8);
	put32(h + 0x60, p->type == TYPE_MBR ? 0 : MODVER);
	if ( p->type == TYPE_MBR )
	{
		memcpy(h + 0x100, "Sony Computer Entertainment Inc.", 32);
		put32(h + 0x120, 2); // APA_MBR_VERSION
		memcpy(h + 0x128, now, 8);
	}
	// libapa apaCheckSum: sum of the 32-bit words after the checksum field
	for ( sum = 0, k = 4; k < 1024; k += 4 )
		sum += get32(h + k);
	put32(h, sum);
}

static char *chd2iso(const char *chd, const char *id)
{
	const char *chdman = getenv("CHDMAN");
	char *iso = malloc(strlen(out) + strlen(id) + 16);
	char *cmd;

	if ( !chdman || !*chdman )
		chdman = "chdman";
	sprintf(iso, "%s.%s.tmp.iso", out, id);
	cmd = malloc(strlen(chdman) + strlen(chd) + strlen(iso) + 64);
	sprintf(cmd, "\"%s\" extractdvd -f -i \"%s\" -o \"%s\"", chdman, chd, iso);
	printf("%s: extracting with %s extractdvd\n", chd, chdman);
	fflush(stdout);
	if ( system(cmd) != 0 )
	{
		remove(iso);
		die("%s: chdman extractdvd failed (a CD CHD made with createcd needs extractcd to an ISO first)", chd);
	}
	free(cmd);
	return iso;
}

static void add_disc(const char *arg)
{
	struct disc *d = &discs[ndiscs];
	const char *eq = strchr(arg, '=');
	size_t idlen = eq ? (size_t)(eq - arg) : 0;
	const char *file;
	unsigned char pvd[6];
	FILE *f;
	int64_t bytes;
	size_t k;
	int i;

	if ( !eq || !idlen || !eq[1] )
		die("%s: expected <id>=<disc image>", arg);
	if ( ndiscs >= MAX_PARTS / 2 )
		die("%s: too many discs", arg);
	if ( idlen > ID_MAX )
		die("%s: partition name longer than 11 characters", arg);
	memcpy(d->id, arg, idlen);
	d->id[idlen] = 0;
	for ( k = 0; k < idlen; k += 1 )
		if ( d->id[k] <= 0x20 || d->id[k] >= 0x7F )
			die("%s: partition name must be printable ASCII without spaces", d->id);
	if ( !strncmp(d->id, "__", 2) )
		die("%s: names starting with __ are reserved for the system partitions", d->id);
	for ( i = 0; i < ndiscs; i += 1 )
		if ( !strcmp(discs[i].id, d->id) )
			die("%s: used twice", d->id);
	file = eq + 1;
	k = strlen(file);
	if ( k > 4 && (!strcmp(file + k - 4, ".chd") || !strcmp(file + k - 4, ".CHD")) )
	{
		d->file = chd2iso(file, d->id);
		d->temp = 1;
	}
	else
		d->file = (char *)file;
	ndiscs += 1;
	f = fopen(d->file, "rb");
	if ( !f || fseek64(f, 0, SEEK_END) )
		die("%s: cannot open", d->file);
	bytes = ftell64(f);
	if ( bytes <= 0 )
		die("%s: empty", d->file);
	if ( bytes % 2048 )
		die("%s: size is not a multiple of 2048 bytes (not an ISO with 2048-byte sectors)", d->file);
	if ( fseek64(f, 16 * 2048, SEEK_SET) || fread(pvd, 1, 6, f) != 6 || memcmp(pvd + 1, "CD001", 5) )
		die("%s: no ISO 9660 volume descriptor at sector 16", d->file);
	fclose(f);
	if ( bytes / 2048 > MAX_SECTORS / 4 )
		die("%s: too large", d->file);
	d->sectors = (uint32_t)(bytes / 2048);
}

static void add_part(uint32_t start, uint32_t length, const char *id, uint16_t type, struct disc *d)
{
	if ( nparts >= MAX_PARTS )
		die("%s: too many partitions", out);
	parts[nparts].start = start;
	parts[nparts].length = length;
	parts[nparts].id = id;
	parts[nparts].type = type;
	parts[nparts].disc = d;
	nparts += 1;
}

static void layout(void)
{
	uint64_t pos = MBR_LEN;
	int i;

	add_part(0, MBR_LEN, "__mbr", TYPE_MBR, NULL);
	for ( i = 0; i < ndiscs; i += 1 )
	{
		struct disc *d = &discs[i];
		uint64_t need = DATA + (uint64_t)d->sectors * 4;
		uint64_t len = MBR_LEN;
		uint64_t start;

		while ( len < need )
			len *= 2;
		start = (pos + len - 1) & ~(len - 1);
		if ( start + len > MAX_SECTORS )
			die("%s: image would be larger than the 128 GiB 28-bit LBA limit", out);
		// free partitions: largest aligned power of two that fits
		while ( pos < start )
		{
			uint64_t s = MBR_LEN;

			while ( pos % (s * 2) == 0 && pos + s * 2 <= start )
				s *= 2;
			add_part((uint32_t)pos, (uint32_t)s, "", 0, NULL);
			pos += s;
		}
		add_part((uint32_t)start, (uint32_t)len, d->id, TYPE_DISC, d);
		pos = start + len;
		printf("%-11s %s: %u sectors, partition at sector 0x%x, %u MiB\n", d->id, d->file, (unsigned)d->sectors,
			(unsigned)start, (unsigned)(len / 2048));
	}
}

int main(int argc, char **argv)
{
	unsigned char h[1024];
	unsigned char *buf;
	uint32_t total;
	int64_t size;
	time_t t = time(NULL);
	struct tm *tm = gmtime(&t);
	int last;
	int i;

	if ( argc > 1 && !strcmp(argv[1], "-c") )
	{
		chunks = 1;
		argv += 1;
		argc -= 1;
	}
	if ( argc < 3 )
	{
		fprintf(stderr, "usage: hddhenshin [-c] <out> <id>=<disc image>...\n");
		return 1;
	}
	out = argv[1];
	for ( i = 2; i < argc; i += 1 )
		add_disc(argv[i]);
	layout();
	total = parts[nparts - 1].start + parts[nparts - 1].length;

	// apa_ps2time_t: unused, sec, min, hour, day, month, year (UTC, as on the 2x6 HDDs)
	now[0] = 0;
	now[1] = tm->tm_sec;
	now[2] = tm->tm_min;
	now[3] = tm->tm_hour;
	now[4] = tm->tm_mday;
	now[5] = tm->tm_mon + 1;
	put16(now + 6, tm->tm_year + 1900);

	// A chunk left over from an earlier, larger image would change the disk size.
	if ( chunks )
		for ( i = 0; i < MAX_CHUNKS; i += 1 )
			remove(chunk_name(i));

	buf = malloc(COPY_BUF);
	for ( i = 0; i < nparts; i += 1 )
	{
		const struct part *p = &parts[i];
		const struct disc *d = p->disc;
		uint32_t s;
		size_t n;
		FILE *f;

		header(i, h);
		write_at(p->start, h, sizeof(h));
		if ( !d )
			continue;
		memset(h, 0, SEC);
		memcpy(h, "HDDHENSHIN", 10);
		put32(h + 0x10, 1);
		put32(h + 0x14, DATA);
		put32(h + 0x18, d->sectors);
		write_at(p->start + DESC, h, SEC);
		f = fopen(d->file, "rb");
		if ( !f )
			die("%s: cannot open", d->file);
		s = p->start + DATA;
		while ( (n = fread(buf, 1, COPY_BUF, f)) > 0 )
		{
			write_at(s, buf, n);
			s += (uint32_t)(n / SEC);
		}
		fclose(f);
	}
	free(buf);

	// The disk size is the end of the file (raw) or of the last chunk (-c).
	size = (int64_t)total * SEC;
	last = chunks ? (int)((size - 1) / CHUNK) : 0;
	if ( truncate_file(target(last), chunks ? size - last * CHUNK : size) )
		die("%s: cannot set the size", chunk_name(last));
	for ( i = 0; i < MAX_CHUNKS; i += 1 )
		if ( files[i] && fclose(files[i]) )
			die("%s: write error", chunk_name(i));
	cleanup();
	printf("%s: %u sectors (%u MiB), %d disc partition(s)\n", out, (unsigned)total, (unsigned)(total / 2048), ndiscs);
	return 0;
}
