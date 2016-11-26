static const char *configfile  = "config.cfg";
static const char *outputdir   = "output";
static const char *templatedir = "templates";
static const char *pagesdir    = "pages";

enum { BlockHeader = 0, BlockItem, BlockFooter, BlockLast };

static struct {
        char *name;
        /* blocks: header, item, footer */
	struct {
		char *name; /* filename */
		char *data; /* content (set at runtime) */
	} blocks[BlockLast];
        /* output FILE * (set at runtime) */
        FILE *fp;
} templates[] = {
	{
		.name = "atom.xml", .blocks = {
			{ .name = "header.xml" },
			{ .name = "item.xml" },
			{ .name = "footer.xml" }
		}
	},
	{
		.name = "index.html", .blocks = {
			{ .name = "header.html" },
			{ .name = "item.html" },
			{ .name = "footer.html" }
		}
	},
	{
		.name = "page", .blocks = {
			{ .name = "header.html" },
			{ .name = "item.html" },
			{ .name = "footer.html" }
		}
	},
	{
		.name = "rss.xml", .blocks = {
			{ .name = "header.xml" },
			{ .name = "item.xml" },
			{ .name = "footer.xml" }
		}
	},
	{
		.name = "sitemap.xml", .blocks = {
			{ .name = "header.xml" },
			{ .name = "item.xml" },
			{ .name = "footer.xml" }
		}
	},
	{
		.name = "urllist.txt", .blocks = {
			{ .name = "header.txt" },
			{ .name = "item.txt" },
			{ .name = "footer.txt" }
		}
	}
};
