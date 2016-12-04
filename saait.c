#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* string and byte-length */
#define STRP(s)    s,sizeof(s)-1
#define LEN(s)     (sizeof(s)/sizeof(*s))

struct config {
	struct variable *vars;
};

struct variable {
	char *key;
	char *value;
	/* linked-list */
	struct variable *next;
};

#include "arg.h"
char *argv0;

#include "config.h"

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

char *
estrdup(const char *s)
{
	char *p;

	if (!(p = strdup(s))) {
		fprintf(stderr, "strdup: %s\n", strerror(errno));
		exit(1);
	}
	return p;
}

/* for compatibility (non-POSIX 2008) strndup is implemented */
char *
estrndup(const char *s, size_t n)
{
	char *p, *e;
	size_t l;

	/* strnlen */
	e = memchr(s, 0, n);
	l = e ? e - s : n;

	if (!(p = malloc(l + 1))) {
		fprintf(stderr, "strndup: %s\n", strerror(errno));
		exit(1);
	}
	memcpy(p, s, l);
	p[l] = '\0';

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

char *
readfile(const char *file)
{
	FILE *fp;
	char *buf = NULL;
	size_t n, len = 0, size = 0;

	fp = efopen(file, "rb");
	buf = ecalloc(1, size + 1); /* always allocate an empty buffer */
	while (!feof(fp)) {
		if (len + BUFSIZ + 1 > size) {
			/* non-greedy allocation (common case is small textfiles) */
			size += BUFSIZ;
			if (!(buf = realloc(buf, size + 1))) {
				fprintf(stderr, "realloc: %s\n", strerror(errno));
				exit(1);
			}
		}
		if (!(n = fread(&buf[len], 1, BUFSIZ, fp)))
			break;
		len += n;
		buf[len] = '\0';
	}
	if (ferror(fp)) {
		fprintf(stderr, "fread: file: %s %s\n", file, strerror(errno));
		exit(1);
	}
	fclose(fp);

	return buf;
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
	char *data;

	c = ecalloc(1, sizeof(*c));
	data = readfile(file);
	c->vars = parsevars(data);
	free(data);

	return c;
}

void
writepage(FILE *fp, const char *filename, struct config *c, char *s)
{
	struct variable *var, *v;
	char *key, *e, *value;
	size_t keylen, line = 0;
	int op;

	for (; *s; s++) {
		op = *s;
		switch (*s) {
		case '%': /* insert contents of filename set in variable */
		case '#': /* insert value non-escaped */
		case '$': /* insert value escaped */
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
		for (keylen = 0; *s && *s != '}'; s++)
			keylen++;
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

		switch (op) {
		case '%':
			if (value[0]) {
				value = readfile(value);
				fputs(value, fp);
				free(value);
			}
			for (e = s; *e && *e != '}'; e++)
				;
			s = e;
			break;
		case '$':
			xmlencode(value, fp);
			break;
		case '#':
			fputs(value, fp);
			break;
		}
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
	struct config *c;
	struct block *b;
	struct variable *v;
	char *base, *filename, *p;
	char file[PATH_MAX], htmlfile[PATH_MAX], outputfile[PATH_MAX];
	int i, j, k, r;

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

	/* global config */
	global = readconfig(configfile);

	/* load templates: all templates must be loaded correctly first. */
	for (i = 0; i < LEN(templates); i++) {
		for (j = 0; j < LEN(templates[i].blocks); j++) {
			b = &templates[i].blocks[j];
			r = snprintf(file, sizeof(file), "%s/%s", templatedir, b->name);
			if (r < 0 || (size_t) r >= sizeof(file)) {
				fprintf(stderr, "path truncated: '%s/%s'\n", templatedir, b->name);
				exit(1);
			}
			b->data = readfile(file);
		}
	}

	/* header */
	for (i = 0; i < LEN(templates); i++) {
		if (!strcmp(templates[i].name, "page"))
			continue;
		r = snprintf(file, sizeof(file), "%s/%s", outputdir, templates[i].name);
		if (r < 0 || (size_t) r >= sizeof(file)) {
			fprintf(stderr, "path truncated: '%s/%s'\n", outputdir, templates[i].name);
			exit(1);
		}
		templates[i].fp = efopen(file, "wb");
		b = &templates[i].blocks[BlockHeader];
		writepage(templates[i].fp, b->name, NULL, b->data);
	}

	/* pages */
	for (i = 1; i < argc; i++) {
		if ((p = strrchr(argv[i], '.')))
			base = estrndup(argv[i], p - argv[i]);
		else
			base = estrdup(argv[i]);

		/* read config */
		c = readconfig(argv[i]);

		/* read file data */
		r = snprintf(htmlfile, sizeof(htmlfile), "%s.html", base);
		if (r < 0 || (size_t)r >= sizeof(htmlfile)) {
			fprintf(stderr, "path truncated: '%s.html'\n", base);
			exit(1);
		}
		/* set htmlfile if not set */
		if (!getvar(c->vars, "htmlfile"))
			setvar(&c->vars, newvar("htmlfile", htmlfile));

		/* set HTML output filename (with part removed), allow to override it. */
		if (!getvar(c->vars, "filename")) {
			if ((p = strrchr(htmlfile, '/')))
				setvar(&c->vars, newvar("filename", &htmlfile[p - htmlfile + 1]));
			else
				setvar(&c->vars, newvar("filename", htmlfile));
		}
		/* get output filename */
		v = getvar(c->vars, "filename");
		filename = v->value;

		/* item block */
		for (j = 0; j < LEN(templates); j++) {
			/* TODO: page is a special case for now */
			if (!strcmp(templates[j].name, "page")) {
				/* output file */
				r = snprintf(outputfile, sizeof(outputfile), "%s/%s", outputdir, filename);
				if (r < 0 || (size_t)r >= sizeof(outputfile)) {
					fprintf(stderr, "path truncated: '%s/%s'\n", outputdir, filename);
					exit(1);
				}

				templates[j].fp = efopen(outputfile, "wb");
				for (k = 0; k < LEN(templates[j].blocks); k++) {
					b = &templates[j].blocks[k];
					writepage(templates[j].fp, b->name, c, b->data);
				}
				fclose(templates[j].fp);
				templates[j].fp = NULL;
			} else {
				b = &templates[j].blocks[BlockItem];
				writepage(templates[j].fp, b->name, c, b->data);
			}
		}
		free(base);
		freevars(c->vars);
		free(c);
	}

	for (i = 0; i < LEN(templates); i++) {
		if (!strcmp(templates[i].name, "page"))
			continue;
		b = &templates[i].blocks[BlockFooter];
		writepage(templates[i].fp, b->name, NULL, b->data);
	}

	return 0;
}
