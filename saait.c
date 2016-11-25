#include <sys/stat.h>
#include <sys/types.h>

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* string and byte-length */
#define STRP(s)    s,sizeof(s)-1

#include "arg.h"
char *argv0;

#define LEN(s) (sizeof(s) / sizeof(*s))

struct config {
	struct variable *vars;
};

struct variable {
	char *key;
	char *value;
	/* linked-list */
	struct variable *next;
};

struct template {
	char *name;
	/* output file */
	FILE *fp;
	/* blocks: header, item, footer */
	char *header, *item, *footer;
	/* linked-list */
	struct template *next;
};

static struct config *global;

/* Escape characters below as HTML 2.0 / XML 1.0. */
void
xmlencode(const char *s, FILE *fp)
{
	for (; *s; s++) {
		switch(*s) {
		case '<':  fputs("&lt;",   fp); break;
		case '>':  fputs("&gt;",   fp); break;
		case '\'': fputs("&apos;", fp); break;
		case '&':  fputs("&amp;",  fp); break;
		case '"':  fputs("&quot;", fp); break;
		default:   fputc(*s, fp);
		}
	}
}

void *
estrdup(const char *s)
{
	void *p;

	if (!(p = strdup(s))) {
		fprintf(stderr, "strdup: %s\n", strerror(errno));
		exit(1);
	}
	return p;
}

void *
estrndup(const char *s, size_t maxlen)
{
	void *p;

	if (!(p = strndup(s, maxlen))) {
		fprintf(stderr, "strndup: %s\n", strerror(errno));
		exit(1);
	}
	return p;
}

void *
ecalloc(size_t nmemb, size_t size)
{
	void *p;

	if (!(p = calloc(nmemb, size))) {
		fprintf(stderr, "calloc: %s\n", strerror(errno));
		exit(1);
	}
	return p;
}

FILE *
efopen(const char *path, const char *mode)
{
	FILE *fp;

	if (!(fp = fopen(path, mode))) {
		fprintf(stderr, "fopen: %s, mode: %s: %s\n",
			path, mode, strerror(errno));
		exit(1);
	}
	return fp;
}

long long
datetounix(long long year, int mon, int day, int hour, int min, int sec)
{
	static const int secs_through_month[] = {
		0, 31 * 86400, 59 * 86400, 90 * 86400,
		120 * 86400, 151 * 86400, 181 * 86400, 212 * 86400,
		243 * 86400, 273 * 86400, 304 * 86400, 334 * 86400 };
	int is_leap = 0, cycles, centuries = 0, leaps = 0, rem;
	long long t;

	if (year - 2ULL <= 136) {
		leaps = (year - 68) >> 2;
		if (!((year - 68) & 3)) {
			leaps--;
			is_leap = 1;
		} else {
			is_leap = 0;
		}
		t = 31536000 * (year - 70) + 86400 * leaps;
	} else {
		cycles = (year - 100) / 400;
		rem = (year - 100) % 400;
		if (rem < 0) {
			cycles--;
			rem += 400;
		}
		if (!rem) {
			is_leap = 1;
		} else {
			if (rem >= 300)
				centuries = 3, rem -= 300;
			else if (rem >= 200)
				centuries = 2, rem -= 200;
			else if (rem >= 100)
				centuries = 1, rem -= 100;
			if (rem) {
				leaps = rem / 4U;
				rem %= 4U;
				is_leap = !rem;
			}
		}
		leaps += 97 * cycles + 24 * centuries - is_leap;
		t = (year - 100) * 31536000LL + leaps * 86400LL + 946684800 + 86400;
	}
	t += secs_through_month[mon];
	if (is_leap && mon >= 2)
		t += 86400;
	t += 86400LL * (day - 1);
	t += 3600LL * hour;
	t += 60LL * min;
	t += sec;

	return t;
}

/* Get timezone from string, return time offset in seconds from UTC.
 * NOTE: only parses timezones in RFC-822, other timezones are ambiguous
 * anyway. If needed you can add some yourself, like "cest", "cet" etc. */
int
gettzoffset(const char *s, long *off)
{
	static struct {
		char *name;
		size_t len;
		int offhour;
	} tzones[] = {
		{ STRP("A"),   -1 * 3600 },
		{ STRP("CDT"), -5 * 3600 },
		{ STRP("CST"), -6 * 3600 },
		{ STRP("EDT"), -4 * 3600 },
		{ STRP("EST"), -5 * 3600 },
		{ STRP("GMT"),         0 },
		{ STRP("M"),   -2 * 3600 },
		{ STRP("MDT"), -6 * 3600 },
		{ STRP("MST"), -7 * 3600 },
		{ STRP("N"),    1 * 3600 },
		{ STRP("PDT"), -7 * 3600 },
		{ STRP("PST"), -8 * 3600 },
		{ STRP("UT"),          0 },
		{ STRP("UTC"),         0 },
		{ STRP("Y"),   12 * 3600 },
		{ STRP("Z"),           0 },
	};
	const char *p;
	int tzhour = 0, tzmin = 0;
	size_t i, namelen;

	for (; *s && isspace((int)*s); s++)
		;
	switch (*s) {
	case '-': /* offset */
	case '+':
		for (i = 0, p = s + 1; i < 2 && *p && isdigit(*p); i++, p++)
			tzhour = (tzhour * 10) + (*p - '0');
		if (*p && !isdigit(*p))
			p++;
		for (i = 0; i < 2 && *p && isdigit(*p); i++, p++)
			tzmin = (tzmin * 10) + (*p - '0');
		*off = ((tzhour * 3600) + (tzmin * 60)) * (s[0] == '-' ? -1 : 1);
		return 1;
	default: /* timezone name */
		for (i = 0; *s && isalpha((int)s[i]); i++)
			;
		namelen = i; /* end of name */
		/* optimization: these are always non-matching */
		if (namelen < 1 || namelen > 3)
			return 0;
		/* compare tz and adjust offset relative to UTC */
		for (i = 0; i < sizeof(tzones) / sizeof(*tzones); i++) {
			if (tzones[i].len == namelen &&
			    !strncmp(s, tzones[i].name, namelen)) {
				*off = tzones[i].offhour;
				return 1;
			}
		}
	}
	return 0;
}

int
parsetime(const char *s, time_t *tp, struct tm *tm, long *tzoff)
{
	const char *end = NULL;
	int va[6] = { 0 }, i, v, vi;
	long long l;
	long off = 0;
	struct tm tmp;
	time_t t;

	for (; *s && isspace((int)*s); s++)
		;
	if (!isdigit((int)*s))
		return -1;

	/* format "%Y-%m-%d %H:%M:%S" or "%Y-%m-%dT%H:%M:%S" */
	vi = 0;
	for (; *s && vi < 6; vi++) {
		for (i = 0, v = 0; *s && i < 4 && isdigit((int)*s); s++, i++)
			v = (v * 10) + (*s - '0');
		va[vi] = v;
		if ((vi < 2 && *s == '-') ||
		    (vi == 2 && (*s == 'T' || isspace((int)*s))) ||
		    (vi > 2 && *s == ':'))
			s++;
	}
	/* TODO: only if seconds are parsed (vi == 5)? */
	/* skip milliseconds for: %Y-%m-%dT%H:%M:%S.000Z */
	if (*s == '.') {
		for (s++; *s && isdigit((int)*s); s++)
			;
	}
	end = s;

	/* invalid range */
	if (va[0] < 0 || va[0] > 9999 ||
	    va[1] < 1 || va[1] > 12 ||
	    va[2] < 1 || va[2] > 31 ||
	    va[3] < 0 || va[3] > 23 ||
	    va[4] < 0 || va[4] > 59 ||
	    va[5] < 0 || va[5] > 59)
		return -1;

	l = datetounix(va[0] - 1900, va[1] - 1, va[2], va[3], va[4], va[5]);
	t = (time_t)l; /* TODO: bug if sizeof(time_t) != sizeof(long long) ? */

	/* if no timezone found use localtime */
	if (!gettzoffset(end, &off)) {
		if (!localtime_r(&t, &tmp)) {
			fprintf(stderr, "localtime_r: %s\n", strerror(errno));
			exit(1);
		}
		off = tmp.tm_gmtoff;
	}
	if (!gmtime_r(&t, &tmp)) {
		fprintf(stderr, "gmtime_r: %s\n", strerror(errno));
		exit(1);
	}
	tmp.tm_gmtoff = off;

	if (tp)
		*tp = l;
	if (tm)
		memcpy(tm, &tmp, sizeof(*tm));
	if (tzoff)
		*tzoff = off;
	return 0;
}

char *
readfile(const char *file)
{
	FILE *fp;
	char buf[BUFSIZ], *s = NULL;
	size_t n, len = 0, size = 0;

	fp = efopen(file, "rb");
	s = ecalloc(1, size + 1);
	while (!feof(fp)) {
		if (!(n = fread(buf, 1, sizeof(buf), fp)))
			break;
		if (len + n > size) {
			size = size ? size * 2 : sizeof(buf); /* greedy allocation */
			if (!(s = realloc(s, size + 1))) {
				fprintf(stderr, "realloc: %s\n", strerror(errno));
				exit(1);
			}
		}
		memcpy(&s[len], buf, n);
		len += n;
		s[len] = '\0';
	}
	if (ferror(fp)) {
		fprintf(stderr, "fread: file: %s %s\n", file, strerror(errno));
		exit(1);
	}
	fclose(fp);

	return s;
}

struct variable *
newvar(const char *key, const char *value)
{
	struct variable *v;

	v = ecalloc(1, sizeof(*v));
	v->key = estrdup(key);
	v->value = estrdup(value);

	return v;
}

/* uses var->key as key */
void
setvar(struct variable **vars, struct variable *var)
{
	struct variable *v;

	/* new */
	if (!*vars) {
		*vars = var;
		return;
	}

	/* search: set or append */
	for (v = *vars; v; v = v->next) {
		if (!strcmp(var->key, v->key)) {
			free(v->key);
			free(v->value);
			v->key = var->key;
			v->value = var->value;
			/* NOTE: keep v->next */
			return;
		}
		/* append */
		if (!v->next) {
			var->next = NULL;
			v->next = var;
			return;
		}
	}
}

struct variable *
getvar(struct variable *vars, char *key)
{
	struct variable *v;

	for (v = vars; v; v = v->next)
		if (!strcmp(key, v->key))
			return v;
	return NULL;
}

char *
getvardefault(struct variable *vars, char *key, char *def)
{
	struct variable *v;
	char *ret;

	if (!(v = getvar(vars, key)))
		ret = def;
	return v->value;
}

void
freevars(struct variable *vars)
{
	struct variable *v, *tmp;

	for (v = vars; v; ) {
		tmp = v->next;
		free(v->key);
		free(v->value);
		free(v);
		v = tmp;
	}
}

struct variable *
parsevars(const char *s)
{
	struct variable *vars = NULL, *v;
	const char *keystart, *keyend, *valuestart, *valueend;

	for (; *s; ) {
		/* comment */
		if (*s == '#') {
			for (; *s; s++) {
				if (*s == '\n') {
					s++;
					break;
				}
			}
			continue;
		}

		keystart = keyend = s;
		valuestart = valueend = NULL;

		/* variable: key=value */
		for (; *s && *s != '\n'; s++) {
			if (*s == '=') {
				keyend = s;
				valuestart = ++s;
				break;
			}
		}
		for (; *s; s++) {
			if (*s == '\n') {
				valueend = s++;
				break;
			}
		}
		/* no variable: skip */
		if (!*keystart || !valuestart || !valueend)
			continue;

		v = ecalloc(1, sizeof(*v));
		v->key = estrndup(keystart, keyend - keystart);
		v->value = estrndup(valuestart, valueend - valuestart);

		setvar(&vars, v);
	}
	return vars;
}

struct config *
readconfig(const char *file)
{
	struct config *c;

	c = ecalloc(1, sizeof(*c));
	c->vars = parsevars(readfile(file));

	return c;
}

void
writepage(FILE *fp, const char *filename, struct config *c, char *s)
{
	struct variable *var, *v;
	struct tm tm;
	time_t t;
	int op, tmp;
	char *key, escape, *e, *value, outtime[256];
	size_t keylen, line = 0;

	for (; *s; s++) {
		/* TODO: error if unterminated */
		op = *s;
		switch (op) {
		case '%': /* insert contents of filename set in variable */
		case '#': /* insert value non-escaped */
		case '$': /* insert value escaped */
			escape = (*s == '$');
			if (*(s + 1) == '{') {
				s += 2;
				break;
			}
			fputc(*s, fp);
			continue;
		case '\n':
			line++; /* FALLTHROUGH */
		default:
			fputc(*s, fp);
			continue;
		}

		/* variable case */
		for (; *s && isspace(*s); s++)
			;
		key = s;
		for (keylen = 0; *s; s++) {
			if (*s == '}' || *s == '@')
				break;
			keylen++;
		}
		/* trim right whitespace */
		for (; keylen && isspace(key[keylen - 1]); )
			keylen--;

		/* page config variables */
		v = NULL;
		for (var = c ? c->vars: NULL; var && !v; var = var->next) {
			if (keylen == strlen(var->key) && !strncmp(var->key, key, keylen)) {
				v = var;
				break;
			}
		}
		/* global config variables */
		for (var = global ? global->vars : NULL; var && !v; var = var->next) {
			if (keylen == strlen(var->key) && !strncmp(var->key, key, keylen)) {
				v = var;
				break;
			}
		}
		if (!v) {
			fprintf(stderr, "%s: unknown variable: '%.*s' on line %zu\n",
				filename, (int)keylen, key, line + 1);
			exit(1);
		}
		value = v->value;

		/* TODO: optimize output directly (buffered) */
		if (op == '%') {
			value = readfile(value);
			fputs(value, fp);
			free(value);
			for (e = s; *e && *e != '}'; e++)
				;
			s = e;
			continue;
		}

		/* format date */
		if (*s == '@') {
			for (e = ++s; *e && *e != '}'; e++)
				;

			parsetime(v->value, &t, &tm, NULL);
			/* temporary NUL terminate */
			tmp = *e;
			*e = '\0';

			if (!strftime(outtime, sizeof(outtime), s, &tm)) {
				fprintf(stderr, "strftime: %s\n", strerror(errno));
				exit(1);
			}
			*e = tmp;

			value = outtime;
			s = e;
		}

		if (escape)
			xmlencode(value, fp);
		else
			fputs(value, fp);
	}
}

void
usage(void)
{
	fprintf(stderr, "saait [-c config] [-o outputdir] [-t templatedir] pages...\n");
	exit(1);
}

int
main(int argc, char *argv[])
{
	const char *configfile = "config";
	const char *outputdir = "output";
	const char *templatedir = "templates";
	struct template *templates = NULL, *t, *tc;
	struct config *c;
	DIR *dirp, *dirt;
	struct dirent *dp, *dt;
	char *p, *base, *basefile, file[PATH_MAX], dir[PATH_MAX];
	char outputfile[PATH_MAX];
	int i, r;

#ifdef __OpenBSD__
	if (pledge("stdio cpath rpath wpath", NULL) == -1) {
		fprintf(stderr, "pledge: %s\n", strerror(errno));
		return 1;
	}
#endif

	ARGBEGIN {
	case 'c':
		configfile = EARGF(usage());
		break;
	case 'o':
		outputdir = EARGF(usage());
		break;
	case 't':
		templatedir = EARGF(usage());
		break;
	default:
		usage();
	} ARGEND;

	if (!(dirp = opendir(templatedir))) {
		fprintf(stderr, "opendir: %s: %s\n", templatedir, strerror(errno));
		exit(1);
	}

	while ((dp = readdir(dirp))) {
		/* ignore hidden or file */
		if (dp->d_name[0] == '.' || !(dp->d_type & DT_DIR))
			continue;

		t = calloc(1, sizeof(*t));
		t->name = strdup(dp->d_name);

		r = snprintf(dir, sizeof(dir), "%s/%s", templatedir, dp->d_name);
		if (r < 0 || (size_t)r >= sizeof(dir)) {
			fprintf(stderr, "truncated: %s/%s\n", templatedir, dp->d_name);
			exit(1);
		}
		if (!(dirt = opendir(dir))) {
			fprintf(stderr, "opendir: %s: %s\n", dir, strerror(errno));
			exit(1);
		}
		while ((dt = readdir(dirt))) {
			/* ignore hidden or dir */
			if (dt->d_name[0] == '.' || (dt->d_type & DT_DIR))
				continue;
			/* page is a special case for now */
			if (strcmp(dt->d_name, "page")) {
				r = snprintf(file, sizeof(file), "%s/%s", outputdir, dp->d_name);
				if (r < 0 || (size_t) r >= sizeof(file)) {
					fprintf(stderr, "truncated: %s/%s\n", outputdir, dp->d_name);
					exit(1);
				}
				t->fp = efopen(file, "wb");
			}

			r = snprintf(file, sizeof(file), "%s/%s/%s", templatedir, dp->d_name, dt->d_name);
			if (r < 0 || (size_t) r >= sizeof(file)) {
				fprintf(stderr, "truncated: %s/%s/%s\n", templatedir, dp->d_name, dt->d_name);
				exit(1);
			}

			if (!strcmp(dt->d_name, "item") || strstr(dt->d_name, "item.") == dt->d_name)
				t->item = readfile(file);
			else if (!strcmp(dt->d_name, "header") || strstr(dt->d_name, "header.") == dt->d_name)
				t->header = readfile(file); /* TODO: non-fatal */
			else if (!strcmp(dt->d_name, "footer") || strstr(dt->d_name, "footer.") == dt->d_name)
				t->footer = readfile(file); /* TODO: non-fatal */
		}
		closedir(dirt);

		if (!templates)
			templates = t;
		else
			tc->next = t;
		tc = t;
	}
	closedir(dirp);

	/* global config */
	/* TODO: make optional */
	global = readconfig(configfile);

	for (t = templates; t; t = t->next) {
		if (t->fp)
			writepage(t->fp, "", NULL, t->header);
	}

	/* pages */
	for (i = 1; i < argc; i++) {
		if ((p = strrchr(argv[i], '.')))
			base = estrndup(argv[i], p - argv[i]);
		else
			base = estrdup(argv[i]);

		if ((p = strrchr(base, '/')))
			basefile = estrdup(&base[p - base + 1]);
		else
			basefile = estrdup(base);

		/* read config */
		r = snprintf(file, sizeof(file), "%s.cfg", base);
		if (r < 0 || (size_t)r >= sizeof(file)) {
			fprintf(stderr, "path truncated: '%s'\n", argv[i]);
			exit(1);
		}
		c = readconfig(file);

		/* read file data */
		r = snprintf(file, sizeof(file), "%s.html", base);
		if (r < 0 || (size_t)r >= sizeof(file)) {
			fprintf(stderr, "path truncated: '%s'\n", argv[i]);
			exit(1);
		}

		/* set file if not set */
		if (!getvar(c->vars, "file"))
			setvar(&c->vars, newvar("file", file));

		/* set HTML filename */
		if ((p = strrchr(file, '/')))
			setvar(&c->vars, newvar("filename", &file[p - file + 1]));
		else
			setvar(&c->vars, newvar("filename", file));

		for (t = templates; t; t = t->next) {
			/* TODO: page is a special case for now */
			if (!strcmp(t->name, "page")) {
				/* output file */
				r = snprintf(outputfile, sizeof(outputfile), "%s/%s.html", outputdir, basefile);
				if (r < 0 || (size_t)r >= sizeof(file)) {
					fprintf(stderr, "path truncated: '%s/%s.html'\n", outputdir, basefile);
					exit(1);
				}

				t->fp = efopen(outputfile, "wb");
				writepage(t->fp, file, c, t->header);
				writepage(t->fp, file, c, t->item);
				writepage(t->fp, file, c, t->footer);
				fclose(t->fp);
				t->fp = NULL;
			} else {
				writepage(t->fp, file, c, t->item);
			}
		}

		/* TODO: check using valgrind */
		free(base);
		free(basefile);
		freevars(c->vars);
		free(c);
	}

	for (t = templates; t; t = t->next) {
		if (t->fp) {
			writepage(t->fp, "", NULL, t->footer);
			fclose(t->fp);
		}
		free(t->name);
		free(t->header);
		free(t->item);
		free(t->footer);
	}

	/* cleanup */
	freevars(global->vars);
	free(global);

	return 0;
}
