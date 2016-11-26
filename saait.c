#include <sys/stat.h>
#include <sys/types.h>

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* string and byte-length */
#define STRP(s)    s,sizeof(s)-1
#define LEN(s)     (sizeof(s)/sizeof(*s))

#include "arg.h"
char *argv0;

#include "config.h"

struct config {
	struct variable *vars;
};

struct variable {
	char *key;
	char *value;
	/* linked-list */
	struct variable *next;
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
	char *key, escape, *e, *value;
	size_t keylen, line = 0;
	int op;

	for (; *s; s++) {
		/* TODO: error if unterminated */
		op = *s;
		switch (*s) {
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

		if (escape)
			xmlencode(value, fp);
		else
			fputs(value, fp);
	}
}

int
revalphasort(const struct dirent **d1, const struct dirent **d2)
{
	return -alphasort(d1, d2);
}

int selectcfgfile(const struct dirent *d)
{
	size_t namelen;

	namelen = strlen(d->d_name);

	return (d->d_name[0] != '.' && namelen > 4 &&
	       !strcmp(&d->d_name[namelen - 4], ".cfg"));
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
	char *p, *base, *basefile, file[PATH_MAX], outputfile[PATH_MAX];
	struct dirent **namelist = NULL;
	int entries, c, i, j, r;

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
	case 'd':
	case 'p':
		pagesdir = EARGF(usage());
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
			r = snprintf(file, sizeof(file), "%s/%s/%s", templatedir, templates[i].name, templates[i].blocks[j].name);
			if (r < 0 || (size_t) r >= sizeof(file)) {
				fprintf(stderr, "path truncated: '%s/%s/%s'\n", templatedir, templates[i].name, templates[i].blocks[j].name);
				exit(1);
			}
			templates[i].blocks[j].data = readfile(file);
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
		if ((templates[i].fp = efopen(file, "wb")))
			writepage(templates[i].fp, "", NULL, templates[i].blocks[BlockHeader].data);
	}

	if ((entries = scandir(pagesdir, &namelist, selectcfgfile, revalphasort)) < 0) {
		fprintf(stderr, "scandir: %s\n", strerror(errno));
		exit(1);
	}

	/* pages */
	for (i = 0; i < entries; i++) {
		r = snprintf(file, sizeof(file), "%s/%s", pagesdir, namelist[i]->d_name);
		if (r < 0 || (size_t)r >= sizeof(file)) {
			fprintf(stderr, "path truncated: '%s'\n", argv[i]);
			exit(1);
		}

		if ((p = strrchr(file, '.')))
			base = estrndup(file, p - file);
		else
			base = estrdup(file);

		/* read config */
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

		/* item block */
		for (j = 0; j < LEN(templates); j++) {
			/* TODO: page is a special case for now */
			if (!strcmp(templates[j].name, "page")) {
				if ((p = strrchr(base, '/')))
					basefile = estrdup(&base[p - base + 1]);
				else
					basefile = estrdup(base);

				/* output file */
				r = snprintf(outputfile, sizeof(outputfile), "%s/%s.html", outputdir, basefile);
				if (r < 0 || (size_t)r >= sizeof(file)) {
					fprintf(stderr, "path truncated: '%s/%s.html'\n", outputdir, basefile);
					exit(1);
				}

				templates[j].fp = efopen(outputfile, "wb");
				writepage(templates[j].fp, file, c, templates[j].blocks[BlockHeader].data);
				writepage(templates[j].fp, file, c, templates[j].blocks[BlockItem].data);
				writepage(templates[j].fp, file, c, templates[j].blocks[BlockFooter].data);

				fclose(templates[j].fp);
				templates[j].fp = NULL;
			} else {
				writepage(templates[j].fp, file, c, templates[j].blocks[BlockItem].data);
			}
		}
		free(base);
		free(basefile);
		freevars(c->vars);
		free(c);
	}

	for (i = 0; i < LEN(templates); i++) {
		if (!strcmp(templates[i].name, "page"))
			continue;
		writepage(templates[i].fp, "", NULL, templates[i].blocks[BlockFooter].data);
	}

	return 0;
}
